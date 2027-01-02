#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwrite_3.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace caption {
inline constexpr size_t rasterByteLimit=16*1024*1024;
inline bool fitsRasterSurface(int width,int height,int samples=1){
    return width>0&&height>0&&samples>0&&
        size_t(width)<=rasterByteLimit/sizeof(uint32_t)/height/samples/samples;
}
inline constexpr wchar_t bundledBoldFilename[]=L"NotoSansSC-Bold.otf";

inline size_t rasterPrefix(const std::wstring& text,size_t prefix){
    prefix=std::min(prefix,text.size());
    if(prefix&&prefix<text.size()&&IS_HIGH_SURROGATE(text[prefix-1])&&IS_LOW_SURROGATE(text[prefix]))
        --prefix;
    return prefix;
}

class DWriteFonts {
    template<class T> using ComPtr=Microsoft::WRL::ComPtr<T>;
public:
    using Factory=std::shared_ptr<IDWriteFactory3>;

private:
    Factory factory;

public:
    static Factory createFactory(){
        using CreateFactory=decltype(&DWriteCreateFactory);
        static const auto create=[]{
            auto module=LoadLibraryW(L"dwrite.dll");
            if(!module)return CreateFactory{};
            auto proc=reinterpret_cast<CreateFactory>(GetProcAddress(module,"DWriteCreateFactory"));
            // Keep the DLL loaded while factories, layouts and font collections can outlive a runtime.
            if(!proc)FreeLibrary(module);
            return proc;
        }();
        if(!create)return {};
        // Share an isolated factory while fonts or bitmaps use it. The cache
        // never owns a COM reference that could be released at DLL teardown.
        static std::mutex lock;
        static std::weak_ptr<IDWriteFactory3> cached;
        std::lock_guard guard(lock);
        if(auto factory=cached.lock())return factory;
        ComPtr<IDWriteFactory3> native;
        if(FAILED(create(DWRITE_FACTORY_TYPE_ISOLATED,__uuidof(IDWriteFactory3),
                         reinterpret_cast<IUnknown**>(native.GetAddressOf())))||!native)return {};
        Factory factory(native.Detach(),[](IDWriteFactory3* value){value->Release();});
        cached=factory;
        return factory;
    }

    struct Face {
        ComPtr<IDWriteFontCollection1> collection;
        std::wstring family;
        bool hasNativeBold{};
    };
    std::array<Face,9> faces;
    ComPtr<IDWriteFontFallback> fallback;

    static std::shared_ptr<const DWriteFonts> load(const std::array<std::filesystem::path,9>& files){
        auto dwrite=createFactory();
        if(!dwrite)return {};
        auto fonts=std::make_shared<DWriteFonts>();
        fonts->factory=dwrite;
        for(size_t i=0;i<files.size();++i)
            if(!files[i].empty())fonts->faces[i]=loadFace(*dwrite,files[i],i==0);
        auto& bundled=fonts->faces.front();
        fonts->fallback=makeFallback(*dwrite,bundled);
        if(!fonts->fallback)return {};
        return fonts;
    }

    static ComPtr<IDWriteFontFallback> createSystemFallback(IDWriteFactory3& factory){
        return makeFallback(factory,{});
    }

private:
    static Face loadFace(IDWriteFactory3& dwrite,const std::filesystem::path& path,bool bundled){
        ComPtr<IDWriteFontFile> file;
        std::error_code error;
        const auto absolute=std::filesystem::absolute(path,error);
        if(error||FAILED(dwrite.CreateFontFileReference(absolute.c_str(),nullptr,&file)))return {};
        BOOL supported{};
        UINT32 count{};
        DWRITE_FONT_FILE_TYPE fileType{};
        DWRITE_FONT_FACE_TYPE faceType{};
        if(FAILED(file->Analyze(&supported,&fileType,&faceType,&count))||!supported||count!=1)return {};
        ComPtr<IDWriteFontFaceReference> reference;
        ComPtr<IDWriteFontSetBuilder> builder;
        ComPtr<IDWriteFontSet> set;
        Face face;
        // Preserve slot identity even when two imported files share a family name.
        if(FAILED(dwrite.CreateFontFaceReference(file.Get(),0,DWRITE_FONT_SIMULATIONS_NONE,&reference))||
           FAILED(dwrite.CreateFontSetBuilder(&builder))||
           FAILED(builder->AddFontFaceReference(reference.Get())))return {};
        const bool addedBold=bundled&&addBundledBold(dwrite,*builder.Get(),absolute.parent_path());
        if(FAILED(builder->CreateFontSet(&set))||
           FAILED(dwrite.CreateFontCollectionFromFontSet(set.Get(),&face.collection)))return {};
        ComPtr<IDWriteFontFamily> family;
        ComPtr<IDWriteLocalizedStrings> names;
        if(FAILED(face.collection->GetFontFamily(0,&family))||FAILED(family->GetFamilyNames(&names)))return {};
        ComPtr<IDWriteFont> bold;
        face.hasNativeBold=addedBold&&SUCCEEDED(family->GetFirstMatchingFont(
            DWRITE_FONT_WEIGHT_BOLD,DWRITE_FONT_STRETCH_NORMAL,DWRITE_FONT_STYLE_NORMAL,&bold))&&
            bold->GetWeight()==DWRITE_FONT_WEIGHT_BOLD&&bold->GetSimulations()==DWRITE_FONT_SIMULATIONS_NONE;
        UINT32 index{};
        BOOL found{};
        UINT32 length{};
        if(FAILED(names->FindLocaleName(L"en-us",&index,&found)))return {};
        if(!found)index=0;
        if(FAILED(names->GetStringLength(index,&length)))return {};
        face.family.resize(size_t(length)+1);
        if(FAILED(names->GetString(index,face.family.data(),length+1)))return {};
        face.family.resize(length);
        return face;
    }

    static bool addBundledBold(IDWriteFactory3& dwrite,IDWriteFontSetBuilder& builder,
                               const std::filesystem::path& directory){
        const auto path=directory/bundledBoldFilename;
        std::error_code error;
        if(!std::filesystem::is_regular_file(path,error))return false;
        ComPtr<IDWriteFontSetBuilder1> extended;
        ComPtr<IDWriteFontFile> file;
        return SUCCEEDED(builder.QueryInterface(IID_PPV_ARGS(&extended)))&&
               SUCCEEDED(dwrite.CreateFontFileReference(path.c_str(),nullptr,&file))&&
               SUCCEEDED(extended->AddFontFile(file.Get()));
    }

    static ComPtr<IDWriteFontFallback> makeFallback(IDWriteFactory3& dwrite,const Face& bundled){
        ComPtr<IDWriteFontFallbackBuilder> builder;
        ComPtr<IDWriteFontFallback> system,result;
        constexpr DWRITE_UNICODE_RANGE all{0,0x10ffff};
        const wchar_t* noto=bundled.family.c_str();
        const wchar_t* yahei[]{L"Microsoft YaHei UI",L"Microsoft YaHei"};
        if(FAILED(dwrite.GetSystemFontFallback(&system))||
           FAILED(dwrite.CreateFontFallbackBuilder(&builder))||
           (bundled.collection&&FAILED(builder->AddMapping(&all,1,&noto,1,bundled.collection.Get(),nullptr,nullptr,1)))||
           FAILED(builder->AddMapping(&all,1,yahei,2,nullptr,nullptr,nullptr,1))||
           FAILED(builder->AddMappings(system.Get()))||
           FAILED(builder->CreateFontFallback(&result)))return {};
        return result;
    }
};

class DWriteRaster final : private IDWriteTextRenderer {
    template<class T> using ComPtr=Microsoft::WRL::ComPtr<T>;
public:
    bool layout(IDWriteFactory3& factory,const std::wstring& text,float px,int limit,int align,size_t prefix,
                const wchar_t* family,int slot,const DWriteFonts* fonts,DWRITE_FONT_WEIGHT weight,int pad,
                int& w,int& h,bool& tooWide,float spacing=1.f){
        if(text.size()>UINT32_MAX)return false;
        IDWriteFontCollection* collection=nullptr;
        if(fonts&&slot>=0&&slot<int(fonts->faces.size())){
            const auto& face=fonts->faces[slot];
            if(face.collection){
                collection=face.collection.Get();
                family=face.family.c_str();
            }
        }
        if(!*family)family=L"Microsoft YaHei UI";
        if(!format||collection!=formatCollection.Get()||px!=formatSize||formatFamily!=family||formatWeight!=weight){
            ComPtr<IDWriteTextFormat> nextFormat;
            if(FAILED(factory.CreateTextFormat(family,collection,weight,
                       DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,px,L"zh-CN",&nextFormat)))return false;
            format=std::move(nextFormat);
            formatCollection=collection;formatSize=px;formatFamily=family;formatWeight=weight;
        }
        ComPtr<IDWriteTextLayout> next;
        if(FAILED(factory.CreateTextLayout(text.data(),UINT32(text.size()),format.Get(),
                                          float(limit),0.f,&next)))return false;
        ComPtr<IDWriteTextLayout2> settings;
        if(FAILED(next.As(&settings)))return false;
        if(!fonts&&!systemFallback)systemFallback=DWriteFonts::createSystemFallback(factory);
        auto* fallback=fonts?fonts->fallback.Get():systemFallback.Get();
        if(!fallback||FAILED(settings->SetFontFallback(fallback)))return false;
        if(spacing!=1.f){
            ComPtr<IDWriteTextLayout3> lineLayout;
            const DWRITE_LINE_SPACING lineSpacing{
                DWRITE_LINE_SPACING_METHOD_PROPORTIONAL,spacing,1.f,0.5f,
                DWRITE_FONT_LINE_GAP_USAGE_DEFAULT
            };
            if(FAILED(next.As(&lineLayout))||FAILED(lineLayout->SetLineSpacing(&lineSpacing)))return false;
        }
        // The effect tags glyph runs without splitting the paragraph's shaping.
        if(prefix&&FAILED(next->SetDrawingEffect(this,{0,UINT32(prefix)})))return false;
        DWRITE_TEXT_METRICS metrics{};
        if(FAILED(next->GetMetrics(&metrics)))return false;
        tooWide=metrics.width>float(limit);
        if(tooWide)return false;
        // A rejected oversized layout is retried by the caller at a smaller size.
        constexpr float maxDimension=float(rasterByteLimit/sizeof(uint32_t));
        w=std::max(8,int(std::ceil(std::min(metrics.width,maxDimension)))+2*pad);
        h=int(std::ceil(std::min(metrics.height,maxDimension)))+2*pad;
        const auto alignment=align==0?DWRITE_TEXT_ALIGNMENT_LEADING:
                             align==2?DWRITE_TEXT_ALIGNMENT_TRAILING:DWRITE_TEXT_ALIGNMENT_CENTER;
        if(FAILED(next->SetTextAlignment(alignment)))return false;
        const float extra=float(limit-(w-2*pad));
        originX=pad-extra*align*.5f;
        originY=float(pad);
        layout_=std::move(next);
        return true;
    }

    bool draw(IDWriteFactory3& factory,int w,int h,int ss){
        // Preserve the same per-surface budget as the GDI DIB.
        if(!fitsRasterSurface(w,h,ss)){discardLayout();return false;}
        width=w*ss;height=h*ss;
        const int wider=std::max(pitch,width),taller=std::max(capacityHeight,height);
        if(width>pitch||height>capacityHeight){
            const bool retain=size_t(wider)*taller<=rasterByteLimit/sizeof(uint32_t);
            pitch=retain?wider:width;
            capacityHeight=retain?taller:height;
            pixels_.assign(size_t(pitch)*capacityHeight,0);
            dirty.assign(capacityHeight,{pitch,0});
            dirtyTop=capacityHeight;dirtyBottom=0;
        }
        for(int y=dirtyTop;y<dirtyBottom;++y){
            auto& span=dirty[y];
            if(span.first<span.last)
                std::fill(pixels_.data()+size_t(y)*pitch+span.first,
                          pixels_.data()+size_t(y)*pitch+span.last,0);
            span={pitch,0};
        }
        dirtyTop=capacityHeight;dirtyBottom=0;
        scale=float(ss);
        const HRESULT result=layout_->Draw(&factory,this,originX,originY);
        layout_.Reset();
        return SUCCEEDED(result);
    }

    int stride()const{return pitch;}
    const uint32_t* pixels()const{return pixels_.data();}
    std::vector<DWRITE_HIT_TEST_METRICS> hitRegions(UINT32 start,UINT32 length)const{
        UINT32 count{};
        if(!layout_||!length)return {};
        layout_->HitTestTextRange(start,length,originX,originY,nullptr,0,&count);
        std::vector<DWRITE_HIT_TEST_METRICS> regions(count);
        if(count&&FAILED(layout_->HitTestTextRange(start,length,originX,originY,regions.data(),count,&count)))
            return {};
        regions.resize(count);
        return regions;
    }
    void discardLayout(){layout_.Reset();}
    void clearFontCache(){
        discardLayout();
        format.Reset();
        formatCollection.Reset();
        formatFamily.clear();
        formatSize=0;
    }

private:
#ifdef LC_TEST
    friend struct BitmapTest;
#endif
    struct Span {LONG first,last;};
    std::vector<uint32_t> pixels_;
    std::vector<uint8_t> coverage;
    std::vector<Span> dirty;
    int width{},height{},pitch{},capacityHeight{},dirtyTop{},dirtyBottom{};
    float scale{},originX{},originY{};
    ComPtr<IDWriteTextFormat> format;
    ComPtr<IDWriteFontCollection> formatCollection;
    float formatSize{};
    DWRITE_FONT_WEIGHT formatWeight=DWRITE_FONT_WEIGHT_NORMAL;
    std::wstring formatFamily;
    ComPtr<IDWriteTextLayout> layout_;
    ComPtr<IDWriteFontFallback> systemFallback;

    // DirectWrite calls the renderer synchronously and the layout/effects
    // never escape this object. The owner controls the renderer's lifetime.
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** result) override{
        if(!result)return E_POINTER;
        *result=nullptr;
        if(iid==__uuidof(IUnknown)||iid==__uuidof(IDWritePixelSnapping)||iid==__uuidof(IDWriteTextRenderer)){
            *result=static_cast<IDWriteTextRenderer*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return 1;}
    ULONG STDMETHODCALLTYPE Release() override{return 1;}
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*,BOOL* disabled) override{
        *disabled=TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*,DWRITE_MATRIX* matrix) override{
        *matrix={1,0,0,1,0,0};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*,FLOAT* dpi) override{
        *dpi=scale;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*,FLOAT,FLOAT,const DWRITE_UNDERLINE*,IUnknown*) override{
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*,FLOAT,FLOAT,const DWRITE_STRIKETHROUGH*,IUnknown*) override{
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*,FLOAT,FLOAT,IDWriteInlineObject*,BOOL,BOOL,IUnknown*) override{
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void* context,FLOAT x,FLOAT y,DWRITE_MEASURING_MODE measuring,
            const DWRITE_GLYPH_RUN* run,const DWRITE_GLYPH_RUN_DESCRIPTION*,IUnknown* effect) override{
        if(!run->glyphCount)return S_OK;
        if(std::find(run->glyphIndices,run->glyphIndices+run->glyphCount,0)!=run->glyphIndices+run->glyphCount)
            return E_FAIL; // Never emit DirectWrite's .notdef box.
        const DWRITE_MATRIX transform{scale,0,0,scale,0,0};
        ComPtr<IDWriteGlyphRunAnalysis> analysis;
        // At higher tiers the box filter supplies vertical antialiasing.
        const auto mode=scale==1?DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC:DWRITE_RENDERING_MODE_NATURAL;
        auto hr=static_cast<IDWriteFactory3*>(context)->CreateGlyphRunAnalysis(run,&transform,mode,
               measuring,DWRITE_GRID_FIT_MODE_DEFAULT,DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,x,y,&analysis);
        if(FAILED(hr))return hr;
        constexpr auto texture=DWRITE_TEXTURE_ALIASED_1x1;
        RECT bounds{};
        hr=analysis->GetAlphaTextureBounds(texture,&bounds);
        if(FAILED(hr)||bounds.left>=bounds.right||bounds.top>=bounds.bottom)return hr;
        // One pixel of guard space is required by the shared weight filter.
        if(bounds.left<=0||bounds.top<=0||bounds.right>=width||bounds.bottom>=height)return E_FAIL;
        const size_t count=size_t(bounds.right-bounds.left)*(bounds.bottom-bounds.top);
        if(coverage.size()<count)coverage.resize(count);
        hr=analysis->CreateAlphaTexture(texture,&bounds,coverage.data(),UINT32(count));
        if(FAILED(hr))return hr;
        dirtyTop=std::min(dirtyTop,int(bounds.top));
        dirtyBottom=std::max(dirtyBottom,int(bounds.bottom));
        const auto* row=coverage.data();
        const uint32_t tag=effect?0x10000:0x10001;
        for(LONG py=bounds.top;py<bounds.bottom;++py){
            auto* dest=pixels_.data()+size_t(py)*pitch+bounds.left;
            auto& span=dirty[py];
            const bool overlap=span.first<span.last&&bounds.left<span.last&&span.first<bounds.right;
            span.first=std::min(span.first,bounds.left);
            span.last=std::max(span.last,bounds.right);
            if(!overlap){
                for(LONG px=bounds.left;px<bounds.right;++px)*dest++=*row++*tag;
                continue;
            }
            for(LONG px=bounds.left;px<bounds.right;++px){
                const unsigned alpha=*row++;
                const unsigned prior=*dest>>16;
                const unsigned combined=alpha+(prior*(255-alpha)+127)/255;
                const bool body=(!effect&&alpha)||(*dest&255);
                *dest++=(combined<<16)|(body?combined:0);
            }
        }
        return S_OK;
    }
};
}
