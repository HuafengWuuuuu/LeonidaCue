local frames=0
local history={}
vise.on_tick(function()
 frames+=1
 if frames%60~=1 then return end
 local ok,s=pcall(vise.native.call,"0x0329D4DB2FC4C2D5","->u32")
 local row=tostring(s)
 if ok then
  for _,h in ipairs({"0x82C12348BE8EF532","0x9F04FC8DDB7DC4CA","0xBD161DCEA2827A85"}) do
   local _,v=pcall(vise.native.call,h,h=="0x82C12348BE8EF532" and "u32->u32" or "u32->f32",s)
   row..=" "..tostring(v)
  end
 end
 table.insert(history,row)
 if #history>200 then table.remove(history,1) end
 vise.storage.set("samples",history)
end)
