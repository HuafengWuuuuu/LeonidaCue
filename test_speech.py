from speech_map import identify,packets,sqlite3
db=sqlite3.connect('file:leonida.sqlite?mode=ro',uri=True)
conflicts=list(db.execute('select off,id from npc_asset where digest in (select digest from npc_asset group by digest having count(*)>1)'))
assert len(conflicts)==54
for off,x in conflicts:
    seq=list(packets(off))
    assert identify(db,seq[:16]) is None
    assert identify(db,seq[:42])==x
for off,x in db.execute('select off,id from npc_asset'):
    assert identify(db,list(packets(off)))==x
print('All NPC entries passed; ambiguous prefixes withheld')
