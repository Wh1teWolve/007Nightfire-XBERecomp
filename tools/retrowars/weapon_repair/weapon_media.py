"""Resolve preview sound slots and preserve alpha for the animated C4 LEDs."""
import base64, json, re, io
from PIL import Image

SLOTS = dict(DB_COLT=4, DB_DESERT_EG=5, DC_AK47=11, DC_M4A1=13, DC_FAMAS=14, DC_XM8=16,
    DC_L85A1=15, DC_TAR_21=19, DD_G36C=20, DF_MP5=24, DF_P90=25,
    DF_TMP9=27, DF_MP7A1=29, DG_AUG=34, DG_DRAGUNOV_SVD=37, DG_AI_AW=38,
    DG_AW50F=39, DH_M249=41, DI_WINCHESTER_1300=42, DJ_PZF_3=43, DJ_RPG_7=45,
    DM_K400_GRENADE=51, DO_SMOKE_G=52, DO_FLASH_BANG_1=53)

# Fractions of the first-person clip. These are preview cues for shared
# samples, estimated from the reload sequence rather than game sound events.
RELOAD_CUES = {
    'DC_FAMAS': (.19,.46,.77), 'DG_AUG': (.36,.65,.83),
    'DC_XM8': (.21,.42,.74), 'DC_TAR_21': (.19,.46,.73), 'DF_P90': (.20,.63,.84),
    'DC_AK47': (.22,.61,.80), 'DD_G36C': (.24,.59,.79),
    'DC_L85A1': (.27,.64,.85), 'DC_M4A1': (.20,.54,.79),
    'DB_COLT': (.15,.58,.79), 'DB_DESERT_EG': (.17,.58,.84),
    'DF_MP5': (.25,.60,.82), 'DF_MP7A1': (.25,.58,.82),
    'DF_TMP9': (.2,.57,.79), 'DG_AI_AW': (.23,.61,.83),
    'DG_AW50F': (.28,.63,.84), 'DG_DRAGUNOV_SVD': (.25,.63,.82),
}

def build_media(root,out,preview,groups):
    table=(root/'Data/Weapons.txt').read_text(encoding='cp949',errors='replace')
    slots={int(i):(folder.replace(chr(92),'/'),stem) for i,folder,stem in
        re.findall(r'(?im)^index[ \t]+(\d+)[^\n]*\n(?:[ \t]*//[^\n]*\n)*[ \t]*path\s+(\S+)\s+(\S+)',table)}
    samples={};bindings={}
    def sample(path):
        file=root/path
        if not file.is_file():return None
        if path not in samples:
            raw=file.read_bytes()
            if raw[:4]!=b'RIFF' or raw[8:12]!=b'WAVE':raise ValueError(path)
            samples[path]='data:audio/wav;base64,'+base64.b64encode(raw).decode()
        return path
    for name in groups:
        slot=SLOTS.get(name)
        item=bindings[name]={'slot':slot,'fire':None,'reload':[]}
        if slot not in slots:continue
        folder,stem=slots[slot]
        path=('Data/' if folder.startswith('Sound/') else 'Sound/')+folder+'/'+stem+'.wav'
        item['fire']=sample(path)
        # DF04 is in the MAC10 slot of the old sound table. Surface that ambiguity.
        if name=='DF_TMP9':item['note']='Inferred DF04 slot (table labels it MAC10)'
        if slot>=51:continue
        if slot==41:events=[(.20,'coverup'),(.35,'boxout'),(.56,'boxin'),(.69,'chain'),(.83,'coverdown')]
        else:events=list(zip(RELOAD_CUES.get(name,()),('clipout','clipin','deploy')))
        for fraction,key in events:
            src=sample('Sound/Common/Reload/1st/WR_'+key+'.wav')
            if src:item['reload'].append([fraction,src])
    (out/'sound-bindings.json').write_text(json.dumps(bindings,indent=2))
    if not preview:return ''
    buf=io.BytesIO()
    with Image.open(root/'Texture/1stWeapons/C4_4.DDS') as im:im.convert('RGBA').save(buf,'PNG')
    key='preview/weapon-repair-c4.js'
    (preview/'weapon-repair-c4.js').write_text('receiveAsset("'+key+'","data:image/png;base64,'+base64.b64encode(buf.getvalue()).decode()+'");')
    return 'window.weaponTextureBundles["texture/1stweapons/c4_4.dds"]="'+key+'";window.filteredAudio='+json.dumps(dict(samples=samples,bindings=bindings))+';'
