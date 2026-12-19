"""Cross-check subtitle keys against aligned game ADATs, without saving any sound."""
import lc_paths as lc
import csv
from collections import Counter, defaultdict
import json
from pathlib import Path
from broadcast import StemIndex
from broadcast_filter import read, write, identity
from survey import stem, m, ro


def scan():
    counts=Counter()
    archive=defaultdict(list)
    for b in range(0,len(m)-72,4096):
        if m[b:b+4]!=b'ADAT' or m[b+6]!=0x25:
            continue
        try:
            h,n,r,ch,offset,size=stem(b)
        except (ValueError,KeyError):
            counts['unsupported']+=1
            continue
        counts['parsed']+=1
        archive[h,n,r,ch].append((b,offset,size))
    return counts,archive


def audit(path):
    idx=StemIndex()
    idx.load(ro(lc.DB))
    counts,archive=scan()
    counts['ambiguous_archive_keys']=sum(len(banks)>1 for banks in archive.values())
    counts['catalog_keys']=len(idx.keys)
    counts['one_to_one']=sum(len(refs)==len(archive.get(key,()))==1 for key,refs in idx.keys.items())
    counts['unique_special']=sum(len(refs)==len(archive.get(key,()))==1 and bool(refs & idx.special)
                                 for key,refs in idx.keys.items())
    counts['special_stream_only']=sum(len(idx.streams[key[0]])==1 and bool(refs & idx.special)
                                      for key,refs in idx.keys.items())
    payloads=defaultdict(list)
    for key in idx.keys:
        for b,offset,size in archive.get(key,()):
            payloads[size].append((key,offset))
    evidence={identity(r):r for r in read(path,'stem_audit')}
    selection={identity(r):r for r in read(path,'source_selection') if r['layout']=='37'}
    rows=[]
    unknown=set()
    for item in read(path,'exact_stems'):
        instance=identity(item)
        src=selection[instance]
        key=(int(item['stream'],16),int(item['samples']),int(item['rate']),int(item['channels']))
        banks=archive.get(key,())
        same=[]
        if item['decision']=='exact':
            if len(banks)!=1 or idx.keys.get(key)!={(item['kind'],item['asset'])}:
                raise ValueError(f'conflict for {instance}')
            counts['validated']+=1
        elif len(banks)==1:
            counts['outside_catalog']+=1
            unknown.add(key)
            _,offset,size=banks[0]
            for reference,other in payloads.get(size,()):
                if offset!=other and m[other:other+size]==m[offset:offset+size]:
                    same.extend(idx.keys[reference])
            counts['payload_duplicates']+=int(bool(same))
        else:
            counts['outside_layout_or_ambiguous']+=1
        rows.append((*instance,item['stream'],*key[1:],item['decision'],len(banks),
                     hex(banks[0][0]) if len(banks)==1 else '',item['asset'],item['category'],
                     src['positive_routes'],src['decision'],evidence[instance]['advances_while_linked'],
                     json.dumps(same)))
    counts['outside_unique']=len(unknown)
    write(path,'archive_audit','node generation stream samples rate channels result archive_records bank asset category routes selection advances_while_linked exact_payload_copies',rows)
    (path/'archive_audit.json').write_text(json.dumps(counts,indent=2),encoding='utf8')
    print(counts)


if __name__=='__main__':
    import sys
    audit(Path(sys.argv[1]))
