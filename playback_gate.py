"""Playback contract. Only consumption of a linked, audible voice can publish a cue."""
from dataclasses import dataclass

@dataclass(frozen=True)
class Observation:
    session:int
    voice:int
    generation:int
    sequence:int
    asset:str
    stage:str
    active:bool
    audible:bool
    paused:bool
    sample:int
    rate:int

class Gate:
    def __init__(self):
        self.voices={}
    def receive(self,o):
        key=(o.session,o.voice)
        last=self.voices.get(key)
        if last and (o.generation,o.sequence)<=(last.generation,last.sequence):return None
        if last and last.generation==o.generation and last.stage=='stop':return None
        if o.stage not in ('consumed','stop','pause'):return None
        self.voices[key]=o
        if (o.stage!='consumed' or not o.asset or not o.active or not o.audible or
            o.paused or o.sample<0 or o.rate<=0):return None
        if (last is None or last.generation!=o.generation or last.stage!='consumed' or
            last.asset!=o.asset or not last.active or last.paused or not last.audible or
            last.sample<0 or last.rate!=o.rate or o.sample<=last.sample):return None
        return o.asset,o.sample/o.rate

if __name__=='__main__':
    from dataclasses import replace
    for source in ('police','npc'):
        g=Gate()
        def feed(n,**kw):
            return g.receive(replace(Observation(1,2,0,n,source,'consumed',True,True,False,n*960,48000),**kw))
        for n,name in enumerate(('load','enqueue','decode','dequeue','consumed')):
            assert feed(n,stage=name) is None
        assert feed(5)==(source,0.1)
        assert feed(6,stage='pause') is None and feed(7) is None
        assert feed(8,audible=False) is None and feed(9) is None
        assert feed(10,sample=0) is None
        assert feed(11,stage='stop') is None and feed(12) is None
        assert feed(13,generation=1) is None and feed(14,generation=1)==(source,0.28)
        assert feed(15) is None
    print('Synthetic playback gate passed')
