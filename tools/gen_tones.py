"""Synthesise the 47 candidate alarm/UI tones (16-bit mono 22 050 Hz WAV).
Usage: python3 tools/gen_tones.py OUT_DIR   (needs numpy)
The ten in sounds/ were picked from these; see sounds/README.md.
sounds/notice.wav is notice__soft_bing.wav (made 13 Dec 2026 with tools/gen_notice.py, the same formula
without numpy)."""
import numpy as np, wave, json, os, sys
SR=22050; OUT=sys.argv[1] if len(sys.argv)>1 else "build/tones"; os.makedirs(OUT,exist_ok=True)
def t(d): return np.arange(int(SR*d))/SR
def osc(freq,d,shape="sine",nh=15):
    tt=t(d); f=np.broadcast_to(np.asarray(freq,float),tt.shape) if np.ndim(freq) else np.full(tt.shape,float(freq))
    ph=2*np.pi*np.cumsum(f)/SR
    if shape=="sine": return np.sin(ph)
    y=np.zeros_like(tt)
    for k in range(1,nh+1):
        if shape=="square" and k%2==0: continue
        a=(1/k)*(f*k<SR/2*0.9)
        y+=a*np.sin(k*ph)*(1 if shape=="square" else (-1)**(k+1))
    return y/np.max(np.abs(y)+1e-9)
def env(y,a=0.005,r=0.01,decay=None):
    n=len(y); e=np.ones(n); na=max(1,int(a*SR)); nr=max(1,int(r*SR))
    e[:na]=np.linspace(0,1,na); e[-nr:]*=np.linspace(1,0,nr)
    if decay: e*=np.exp(-t(n/SR)/decay)
    return y*e
def sil(d): return np.zeros(int(SR*d))
def cat(*p): return np.concatenate(p)
def chime(f,d,decay=0.35):  # bell-ish: partials
    y=osc(f,d)+0.5*osc(f*2.01,d)+0.25*osc(f*3.0,d)+0.12*osc(f*4.2,d)
    return env(y/1.87,0.003,0.02,decay)
def beep(f,d,shape="sine",a=0.005,r=0.01): return env(osc(f,d,shape),a,r)
def fit(y,d):  # pad/trim to exact length, fade end
    n=int(SR*d); y=cat(y,sil(max(0,(n-len(y))/SR)))[:n].copy(); k=int(SR*.02); y[-k:]*=np.linspace(1,0,k); return y
S=[]
def add(slot,name,y,desc,loop=False,d=None,peak=0.89):
    if d: y=fit(y,d)
    y=y/np.max(np.abs(y))*peak
    S.append((slot,name,y,desc,loop))
# ---------- ALARM (1.0 s loop) ----------
add("alarm","hi_lo_siren",cat(beep(960,.5,"square",.003,.003),beep(770,.5,"square",.003,.003)),"European two-tone hi-lo siren, 0.5 s each",True)
add("alarm","hi_lo_fast",cat(*[cat(beep(1100,.125,"square",.002,.002),beep(800,.125,"square",.002,.002)) for _ in range(4)]),"Fast hi-lo, 8 alternations per second",True)
sw=np.linspace(500,1500,int(SR*.8)); add("alarm","whoop",cat(env(osc(sw,.8,"square"),.005,.01),sil(.2)),"Rising whoop 500→1500 Hz, gap, repeat",True)
add("alarm","klaxon",cat(env(osc(330,.6,"saw")*0.6+osc(349,.6,"saw")*0.4,.01,.03),sil(.4)),"Harsh detuned klaxon honk",True)
add("alarm","smoke_alarm",cat(beep(3100,.5,"sine",.002,.002),sil(.5)),"Piezo smoke-alarm beep 3.1 kHz, on/off",True)
add("alarm","triple_beep",cat(*[cat(beep(2000,.1,"square"),sil(.08)) for _ in range(3)],sil(.46)),"Beep-beep-beep, pause (alarm clock)",True)
add("alarm","warble",env(osc(1000+250*np.sin(2*np.pi*12*t(1.0)),1.0,"sine"),.003,.003),"Warble tone, 1 kHz ±250 Hz at 12 Hz",True)
add("alarm","yelp",env(osc(800+400*np.abs(((t(1.0)*4)%1)*2-1),1.0,"square"),.003,.003),"Industrial yelp, fast up/down sweeps",True)
add("alarm","red_alert",cat(env(osc(np.linspace(350,950,int(SR*.7)),.7,"square"),.005,.03),sil(.3)),"Rising square sweep, sci-fi red-alert style",True)
am=(np.sin(2*np.pi*25*t(1.0))>0).astype(float); add("alarm","stall_horn",env(osc(620,1.0,"square")*am,.003,.003),"Rapid 25 Hz chopped buzz, aircraft-horn style",True)
add("alarm","pulse_buzz",cat(*[cat(beep(440,.12,"square",.002,.004),sil(.08)) for _ in range(5)]),"Low urgent buzz, 5 pulses/s",True)
add("alarm","dual_tone_pulse",cat(*[cat(env(osc(1400,.15)+osc(1800,.15),.003,.005),sil(.1)) for _ in range(4)]),"Two-frequency pulse, 4/s, piercing",True)
# medical high priority (IEC 60601-1-8 style 3+2 pattern) ~ 1.5s once + gap
hp=lambda f: env(osc(f,.15,"square",7),.01,.02)
med=cat(hp(523),sil(.06),hp(523),sil(.06),hp(523),sil(.22),hp(523),sil(.06),hp(523))
add("alarm","monitor_high",cat(med,sil(.4)),"Patient-monitor high-priority 3+2 pulse pattern",True,d=1.7)
# ---------- WARNING (1.5 s) ----------
add("warning","master_warning",cat(*[cat(chime(1200,.22,.15)+chime(900,.22,.15),sil(.04)) for _ in range(3)]),"Cockpit-style master-warning triple chime",d=1.5)
add("warning","monitor_medium",cat(hp(440),sil(.1),hp(440),sil(.1),hp(440)),"Patient-monitor medium-priority, 3 pulses",d=1.5)
add("warning","double_square",cat(beep(1000,.2,"square"),sil(.1),beep(1000,.2,"square")),"Two hard square beeps",d=1.5)
add("warning","triple_beep_1k2",cat(*[cat(beep(1200,.12,"square"),sil(.08)) for _ in range(3)]),"Three short sharp beeps",d=1.5)
add("warning","low_buzz_x3",cat(*[cat(beep(220,.25,"square"),sil(.1)) for _ in range(3)]),"Three low buzzes, error feel",d=1.5)
add("warning","falling_dong",cat(chime(1046,.5,.25),chime(784,.6,.3),chime(523,.7,.35)),"Descending three-note chime",d=1.5)
add("warning","alert_sweep",cat(env(osc(np.linspace(1500,500,int(SR*.5)),.5,"square"),.003,.02),sil(.1),env(osc(np.linspace(1500,500,int(SR*.5)),.5,"square"),.003,.02)),"Two falling square sweeps",d=1.5)
# ---------- CAUTION (1.0 s) ----------
add("caution","single_chime",chime(880,1.0,.3),"Single soft chime, 880 Hz",d=1.0)
add("caution","ding_dong",cat(chime(988,.45,.2),chime(784,.55,.25)),"Ding-dong, car-door style",d=1.0)
add("caution","double_soft",cat(beep(880,.12),sil(.1),beep(880,.12)),"Two soft sine beeps",d=1.0)
add("caution","master_caution",chime(1320,.6,.18)+fit(chime(990,.6,.18),.6),"Single cockpit-style caution chime",d=1.0)
add("caution","monitor_low",cat(hp(392),sil(.15),hp(330)),"Patient-monitor low-priority, two falling pulses",d=1.0)
# ---------- CHECK ENGINE (1.5 s) ----------
add("check_engine","rise_two",cat(beep(523,.25,"square"),sil(.05),beep(784,.35,"square")),"Low then high square tones",d=1.5)
add("check_engine","three_down_chime",cat(chime(1318,.3,.2),chime(1046,.3,.2),chime(880,.7,.3)),"Three descending chimes",d=1.5)
add("check_engine","long_tone_chime",chime(660,1.5,.6),"One long resonant chime",d=1.5)
add("check_engine","pulse_x4",cat(*[cat(beep(700,.1),sil(.1)) for _ in range(4)]),"Four quick soft pulses",d=1.5)
# ---------- LINK LOST (1.0 s) ----------
add("link_lost","down_two",cat(beep(880,.18,"square"),sil(.04),beep(440,.3,"square")),"High→low two tones",d=1.0)
add("link_lost","down_sweep",env(osc(np.linspace(1200,250,int(SR*.6)),.6),.005,.05),"Falling sine sweep",d=1.0)
add("link_lost","down_three",cat(beep(784,.12),beep(587,.12),beep(392,.3)),"Three falling notes",d=1.0)
# ---------- LINK RESTORED (0.7 s) ----------
add("link_restored","up_two",cat(beep(440,.15,"square"),sil(.03),beep(880,.25,"square")),"Low→high two tones",d=.7)
add("link_restored","up_sweep",env(osc(np.linspace(300,1300,int(SR*.4)),.4),.005,.05),"Rising sine sweep",d=.7)
add("link_restored","up_three",cat(beep(523,.1),beep(659,.1),beep(784,.25)),"Three rising notes (major triad)",d=.7)
# ---------- CONFIRM (0.5 s) ----------
add("confirm","blip",beep(1500,.08),"Short blip",d=.5)
add("confirm","double_blip",cat(beep(1200,.06),sil(.05),beep(1600,.08)),"Two rising blips",d=.5)
add("confirm","soft_chime",chime(1760,.5,.12),"Short bright chime",d=.5)
add("confirm","square_click",beep(2500,.03,"square",.001,.005),"Hard digital click",d=.5)
# ---------- HIGH REV (0.4 s): a cue, not a warning; added 7 Dec 2026, a placeholder to swap ----------
add("high_rev","shift_blip",cat(beep(1568,.06,"square",.002,.004),sil(.03),beep(2093,.13,"square",.002,.02)),"Two quick rising square blips, shift-light style",d=.4)
add("high_rev","rev_zip",env(osc(np.linspace(900,2400,int(SR*.22)),.22,"saw"),.003,.03),"Short rising saw zip",d=.4)
add("high_rev","ping",chime(2349,.4,.09),"One bright short ping",d=.4)
# ---------- NOTICE (0.35 s): engine not started, one quiet bing; half the others' peak ----------
add("notice","soft_bing",chime(1046,.35,.12),"One short soft bing, C6, quick decay, peak 0.45",d=.35,peak=.45)
# ---------- BOOT (2.0 s) ----------
arp=cat(*[beep(f,.12,"square") for f in (262,330,392,523,659,784)],chime(1046,.9,.4)); add("boot","arpeggio_up",arp,"Rising square arpeggio into a chime",d=2.0)
add("boot","power_sweep",cat(env(osc(np.linspace(80,1200,int(SR*1.2))**1,1.2,"saw")*np.linspace(.2,1,int(SR*1.2)),.05,.02),chime(1200,.8,.3)),"Power-up sweep then chime",d=2.0)
add("boot","self_test",cat(*[cat(beep(f,.08,"square"),sil(.05)) for f in (1000,1000,1000,1500,2000)],sil(.2),beep(1000,.4)),"Self-test pips then long tone",d=2.0)
add("boot","chord_swell",env(osc(262,2.0)+osc(392,2.0)+osc(523,2.0)+0.5*osc(659,2.0),.6,.6),"Soft swelling chord",d=2.0)
meta=[]
for i,(slot,name,y,desc,loop) in enumerate(S,1):
    fn=f"{slot}__{name}.wav"; p=os.path.join(OUT,fn)
    w=wave.open(p,"wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
    w.writeframes((np.clip(y,-1,1)*32767).astype("<i2").tobytes()); w.close()
    meta.append(dict(id=i,slot=slot,name=name,file=fn,desc=desc,loop=loop,dur=round(len(y)/SR,2)))
json.dump(meta,open(os.path.join(OUT,"tones.json"),"w"),indent=1)
from collections import Counter; print(len(meta),dict(Counter(m['slot'] for m in meta)))
