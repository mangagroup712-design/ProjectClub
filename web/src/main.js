// ProjectClub Web — WebGL2 edition
// three.js (MIT) + UnrealBloomPass + Meyda (MIT), bundled locally by esbuild.
// No CDN: works offline and on GitHub Pages as static files.
import * as THREE from 'three';
import { EffectComposer } from 'three/addons/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/addons/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/addons/postprocessing/UnrealBloomPass.js';
import { OutputPass } from 'three/addons/postprocessing/OutputPass.js';
import { Pass, FullScreenQuad } from 'three/addons/postprocessing/Pass.js';
import Meyda from 'meyda';

const $ = id => document.getElementById(id);
const clamp=(v,a,b)=>Math.max(a,Math.min(b,v)), lerp=(a,b,t)=>a+(b-a)*t;
const TAU=Math.PI*2;
const params=new URLSearchParams(location.search);

// ---------- palettes (dominant / accent / white budget, native parity) ----------
const PALETTES=[
 {name:'ACID GREEN', dom:[0.05,1,0.25], acc:[0.1,0.85,1]},
 {name:'MAGENTA CYAN', dom:[1,0.05,0.75], acc:[0.05,0.9,1]},
 {name:'ULTRA BLUE', dom:[0.1,0.35,1], acc:[0.65,0.1,1]},
 {name:'HARD RED', dom:[1,0.08,0.05], acc:[1,0.55,0.05]},
 {name:'GOLD VIOLET', dom:[1,0.72,0.05], acc:[0.55,0.15,1]},
 {name:'TOXIC LIME', dom:[0.55,1,0.05], acc:[0.05,1,0.65]},
];
const MODES=['LASER','BARS','LASER+BARS','FLASH','WAVE RIBBON','TERRAIN','WIREFRAME WAVE','ORB'];
const BARCOLS=['PALETTE','GREEN-YELLOW-RED','GREEN','CYAN','MAGENTA','WHITE','ORANGE','BLUE-PURPLE'];
const PATTERNS=["FAN SWEEP","CROSS","CONVERGE","SHEET SCAN","CONE RING","WAVE","BUILD BURST","COUNTER FAN","OPEN/CLOSE FAN","ALTERNATE FAN","SAWTOOTH WALL","VERTICAL SHEET","CURTAIN","PINGPONG CHASE","PYRAMID","GRID","SEARCHLIGHT","X-CROSS","HORIZON SHEETS","COLUMN WALL","PARALLEL WALL","SIDE OPPOSE","HEAD-ON FANS","STAIRCASE","BEAT BLINK","ZIPPER TEETH","DOMINO FALL","DIAGONAL RAIN","BOUNCE ARC","SPLIT OPEN","ROTOR CROSS","DOUBLE FAN","FAN TRIDENT","FAN QUAD SNAP","FAN TOP DIVE","FAN MIRROR WAR","FAN SIDE CLAW","FAN COUNTER HELIX","CROSSFIRE LOW","CROSSFIRE HIGH","CROSS STEP","X SLASH LEFT","X SLASH RIGHT","WALL TILT HARD","WALL COLUMNS FAST","WALL HORIZON DROP","WALL VERTICAL RAIN","WALL PULSE GATE","CHASE L2R HARD","CHASE R2L HARD","CHASE CENTER OUT","CHASE EDGES IN","CHASE BOUNCE DROP","SCISSORS PAIRS","CROWN SPIKES","WATERFALL CASCADE","HOURGLASS WAIST","BOWTIE SIDES","ZIGZAG FENCE","ARCH BRIDGE","COMET TAILS","EQ PULSE COLUMNS","SPLIT V DROP","SPLIT INVERTED V","CROSSHATCH WEAVE","GEO POLYGON","GEO STAR","GEO CONCENTRIC","GEO HONEYCOMB","GEO TORUS KNOT","GEO LISSAJOUS"];
const FAMILY=[0,1,2,3,4,5,6,0,0,9,5,3,3,10,7,7,8,1,3,8,8,9,9,11,11,7,11,13,10,14,15,0,0,0,0,0,0,0,1,1,1,1,1,8,8,8,8,8,10,10,10,10,10,1,0,8,1,9,11,7,13,8,14,14,7,16,16,16,16,16,16];
const SECTIONS=[42,112,8,7,114,43,8,114,114,42,114,15,7,26,26,7,82,112,7,26,114,58,26,58,114,112,114,47,112,90,114,58,112,80,112,48,80,112,80,112,48,80,80,112,80,48,112,80,80,80,112,112,80,80,112,48,112,80,112,50,112,82,80,112,112,123,122,127,127,126,127];
const MAXLIT=[.42,.40,.42,.22,.34,.38,.44,.36,.44,.44,.46,.34,.46,.42,.46,.36,.16,.40,.14,.48,.44,.40,.46,.46,.44,.48,.46,.42,.42,.48,.40,.50,.52,.50,.48,.56,.44,.54,.48,.48,.44,.42,.42,.56,.54,.40,.50,.52,.38,.38,.44,.44,.46,.50,.48,.46,.42,.30,.50,.46,.40,.50,.50,.50,.48,.95,.95,.95,.95,.95,.95];
const GENRES=['BIGROOM','TECHNO','HARDSTYLE','GABBER','HOUSE','TECH HOUSE','PROGRESSIVE','TRANCE','FUTURE BASS','FUTURE BOUNCE','RAW','UPTEMPO','LOWTEMPO','HARD TECHNO','INDUSTRIAL','PSY','DUBSTEP','DNB','FRENCHCORE'];

const S={mode:0,pal:0,barCol:1,bright:1.55,aggro:1.35,sens:1,vol:.7,autoPat:true,autoPal:true,
 black:false,pattern:12,started:false,input:'demo',fps:0,renderScale:1};
if(params.has('mode'))S.mode=clamp(+params.get('mode')||0,0,7);
if(params.has('pattern'))S.pattern=clamp(+params.get('pattern')||0,0,70);
if(params.has('pal'))S.pal=clamp(+params.get('pal')||0,0,5);
if(params.has('scale'))S.renderScale=clamp(+params.get('scale')||1,0.4,1);
if(params.get('auto')==='0')S.autoPat=false;

// ---------- audio analysis ----------
const A={rms:0,loud:0,bass:0,sub:0,kickBand:0,mid:0,high:0,air:0,centroid:0,flux:0,
 kick:0,snare:0,hat:0,pulse:0,kickPulse:0,accent:0,hatPulse:0,bpm:150,beat:0,beatIdx:0,phase:0,vPhase:0,section:'GROOVE',secIdx:1,
 buildProg:0,buildSpeed:1,blackout:0,preDrop:false,intensity:.6,explode:0,flash:0,whiteFlash:0,silence:1,genre:'HARDSTYLE',
 onsets:{kick:0,snare:0,hat:0},bandFlux:{kick:0,snare:0,hat:0},
 bars:new Float32Array(128),barPeak:new Float32Array(128),screech:0};
let actx=null,analyser=null,srcNode=null,stream=null,demoTimer=null,fileEl=null,masterGain=null;
const freqData=new Float32Array(2048), timeData=new Float32Array(4096);
let prevSpec=new Float32Array(2048), onsetHist=[],lastOnset=0,beatTimes=[];
let eShort=0,eLong=0,silenceT=0,dropCool=0,lastFlashT=0;
let buildT=0,blackoutTargetBeat=-1,blackoutStart=0,lastBlackout=-99,vPhaseInit=false,rmsPeak=0;
const fluxHist={kick:[],snare:[],hat:[]},lastBandOnset={kick:-9,snare:-9,hat:-9};
// global brightness gate: silence fade x manual black x pre-drop blackout
function gateF(){return A.silence*(S.black?0:1)*(1-A.blackout);}

function ensureCtx(){ if(actx)return; actx=new (window.AudioContext||window.webkitAudioContext)();
 analyser=actx.createAnalyser(); analyser.fftSize=4096; analyser.smoothingTimeConstant=0.35;
 masterGain=actx.createGain(); masterGain.gain.value=S.vol;
 analyser.connect(masterGain); masterGain.connect(actx.destination); }
function stopInput(){ if(demoTimer){clearInterval(demoTimer);demoTimer=null;}
 if(stream){stream.getTracks().forEach(t=>t.stop());stream=null;}
 if(srcNode){try{srcNode.disconnect()}catch(e){} srcNode=null;}
 if(fileEl){fileEl.pause();} }
async function startInput(kind){ ensureCtx(); await actx.resume(); stopInput(); S.input=kind;
 if(kind==='demo'){ startDemo(); }
 else if(kind==='mic'){ stream=await navigator.mediaDevices.getUserMedia({audio:{echoCancellation:false,noiseSuppression:false,autoGainControl:false}});
   srcNode=actx.createMediaStreamSource(stream); srcNode.connect(analyser); }
 else if(kind==='screen'){ stream=await navigator.mediaDevices.getDisplayMedia({video:true,audio:true});
   if(!stream.getAudioTracks().length) throw new Error('音声トラックなし。「音声を共有」にチェック');
   srcNode=actx.createMediaStreamSource(stream); srcNode.connect(analyser); }
 else if(kind==='file'){ $('fileIn').click(); return; }
 S.started=true; $('start').classList.add('gone'); $('gui').classList.remove('hidden'); }
$('fileIn').addEventListener('change',e=>{ const f=e.target.files[0]; if(!f)return;
 ensureCtx(); stopInput(); if(!fileEl){fileEl=new Audio();fileEl.loop=true;
  srcNode=actx.createMediaElementSource(fileEl); srcNode.connect(analyser);}
 fileEl.src=URL.createObjectURL(f); fileEl.play(); S.input='file';S.started=true;
 $('start').classList.add('gone');$('gui').classList.remove('hidden'); });

// demo synth: 150BPM, 32-bar loop INTRO/GROOVE/BREAK/BUILD/DROP/ANTI
let demoStep=0,demoNext=0;
function startDemo(){ demoStep=0; demoNext=actx.currentTime+0.06;
 const spb=60/150/4; // 16th
 demoTimer=setInterval(()=>{ while(demoNext<actx.currentTime+0.18){ scheduleStep(demoStep,demoNext); demoStep=(demoStep+1)%(32*16); demoNext+=spb; } },40); }
function env(g,t,a,peak,dec){ g.gain.setValueAtTime(0,t); g.gain.linearRampToValueAtTime(peak,t+a);
 g.gain.exponentialRampToValueAtTime(0.001,t+a+dec); }
function osc(type,f0,f1,t,dur,peak){ const o=actx.createOscillator(),g=actx.createGain();
 o.type=type;o.frequency.setValueAtTime(f0,t);o.frequency.exponentialRampToValueAtTime(Math.max(f1,1),t+dur);
 env(g,t,0.003,peak,dur); o.connect(g);g.connect(analyser);o.start(t);o.stop(t+dur+0.1); }
function noise(t,dur,peak,hp){ const len=Math.floor(actx.sampleRate*dur),buf=actx.createBuffer(1,len,actx.sampleRate),d=buf.getChannelData(0);
 for(let i=0;i<len;i++)d[i]=Math.random()*2-1; const s=actx.createBufferSource();s.buffer=buf;
 const f=actx.createBiquadFilter();f.type='highpass';f.frequency.value=hp;const g=actx.createGain();
 env(g,t,0.002,peak,dur);s.connect(f);f.connect(g);g.connect(analyser);s.start(t); }
function scheduleStep(step,t){ const bar=(step/16)|0, s16=step%16, beat=s16%4===0;
 const sec=bar<4?'INTRO':bar<12?'GROOVE':bar<16?'BREAK':bar<20?'BUILD':bar<28?'DROP':'ANTI';
 if(sec==='BREAK'){ if(s16===0){osc('sawtooth',220,220,t,1.4,0.05);osc('sawtooth',261.6,261.6,t,1.4,0.04);osc('sawtooth',329.6,329.6,t,1.4,0.04);} return; }
 if(beat) osc('sine',150,42,t,0.24,sec==='DROP'?0.95:0.75);            // kick
 if(s16%4===2) noise(t,0.05,0.10,6000);                                 // hat
 if((s16===4||s16===12)&&sec!=='INTRO') noise(t,0.12,0.22,1800);       // snare/clap
 if(sec==='BUILD'){ if(s16%2===0)noise(t,0.08,0.05+ (bar-16)*0.03,3000);
   if(s16===0)osc('sawtooth',440*Math.pow(1.059,(bar-16)*3),880*Math.pow(1.059,(bar-16)*3),t,1.5,0.05); }
 if(sec==='DROP'||sec==='GROOVE'||sec==='ANTI'){ const bass=[55,55,65.4,49][bar%4];
   if(s16%4===2)osc('sawtooth',bass*2,bass*2,t,0.16,0.20);
   if(sec==='DROP'&&s16%2===0)osc('square',bass*8,bass*8,t,0.09,0.045); }
 if(sec==='INTRO'&&s16===0)osc('triangle',440,440,t,0.8,0.06);
}

function bandAvg(lo,hi){ const sr=actx?actx.sampleRate:48000,bin=sr/4096;
 let a=Math.max(1,Math.floor(lo/bin)),b=Math.min(2047,Math.ceil(hi/bin)),s=0;
 for(let i=a;i<=b;i++)s+=freqData[i]; return s/Math.max(1,b-a+1); }
let meydaFrame=0;
function analyze(dt,now){ if(!analyser||!S.started){ // idle attract
   A.loud=0.35+0.2*Math.sin(now*0.7);A.bass=0.4;A.kick=Math.max(0,Math.sin(now*TAU*2.5))**8;
   A.kickPulse=A.kick;A.pulse=A.kick;
   A.accent=Math.max(0,Math.sin(now*TAU*2.5+Math.PI))**12;
   A.hatPulse=Math.max(0,Math.sin(now*TAU*5+Math.PI/2))**16;
   A.phase=now*TAU*2.5/4;A.vPhase=A.phase;A.beat=(now*2.5)%1;A.silence=1;A.blackout=0;
   for(let i=0;i<128;i++)A.bars[i]=0.25+0.55*Math.abs(Math.sin(i*0.11+now*2))*Math.exp(-i/70);
   return; }
 analyser.getFloatFrequencyData(freqData); analyser.getFloatTimeDomainData(timeData);
 for(let i=0;i<2048;i++)freqData[i]=clamp((freqData[i]+100)/70,0,1.4);
 let rms=0; for(let i=0;i<4096;i+=2)rms+=timeData[i]*timeData[i];
 rms=Math.sqrt(rms/2048)*S.sens; A.rms=rms;
 // Meyda features every other frame (centroid/flux/chroma-ish)
 if((meydaFrame++&1)===0){ try{ const f=Meyda.extract(['rms','spectralFlatness'],timeData.subarray(0,512));
   if(f)A.flux=clamp((f.spectralFlatness||0),0,1); }catch(e){}
   // spectral centroid from FFT (log-normalised 100Hz..920Hz -> 0..1, EDM-tuned)
   const binHzC=(actx?actx.sampleRate:48000)/4096;let num=0,den=0;
   for(let i=2;i<1400;i++){const m=Math.max(0,freqData[i]-0.5);const w=m*m;num+=i*binHzC*w;den+=w;}
   const centHz=den>0?num/den:200;
   A.centroid=lerp(A.centroid,clamp(Math.log2(Math.max(centHz,50)/100)/3.2,0,1),0.12); }
 A.sub=bandAvg(20,60);A.kickBand=bandAvg(55,140);A.bass=bandAvg(60,250);
 A.mid=bandAvg(400,3000);A.high=bandAvg(4000,10000);A.air=bandAvg(10000,18000);
 A.screech=clamp(bandAvg(900,2600)-A.bass*0.4,0,1);
 for(let i=0;i<128;i++){ const f0=30*Math.pow(16000/30,i/128),f1=30*Math.pow(16000/30,(i+1)/128);
   const v=Math.pow(bandAvg(f0,f1),1.35)*1.25*S.sens;
   A.bars[i]=Math.max(v,A.bars[i]*Math.exp(-dt*7)); A.barPeak[i]=Math.max(A.bars[i],A.barPeak[i]-dt*0.35); }
 // loudness dynamics
 eShort=lerp(eShort,rms,1-Math.exp(-dt/0.15)); eLong=lerp(eLong,rms,1-Math.exp(-dt/6));
 A.loud=clamp(0.25+Math.log10(Math.max(rms,1e-5))*0.28+clamp(eShort/Math.max(eLong,1e-4)-1,-0.5,1)*0.25,0,1.15);
 // silence gate
 if(rms<0.0018*S.sens)silenceT+=dt;else silenceT=0;
 A.silence=lerp(A.silence,silenceT>0.6?0:1,1-Math.exp(-dt/(silenceT>0.6?0.13:0.035)));
 // band-separated onsets: low=kick->beams, mid=snare/lead->accent, high=hat->flash.
 // Per-band spectral flux with adaptive threshold (recent mean) + refractory.
 const srHz=actx?actx.sampleRate:48000,binHz=srHz/4096;
 const bandFlux=(lo,hi)=>{const a=Math.max(1,Math.floor(lo/binHz)),b=Math.min(2047,Math.ceil(hi/binHz));
   let f=0;for(let i=a;i<=b;i++){const d=freqData[i]-prevSpec[i];if(d>0)f+=d;}return f/Math.max(1,b-a+1);};
 let flux=0; for(let i=2;i<900;i+=2){const d=freqData[i]-prevSpec[i];if(d>0)flux+=d;}
 flux/=450;
 const fKick=bandFlux(35,180),fSnare=bandFlux(1200,5000),fHat=bandFlux(6000,16000);
 prevSpec.set(freqData);
 A.bandFlux.kick=fKick;A.bandFlux.snare=fSnare;A.bandFlux.hat=fHat;
 const detect=(name,f,floor,refract)=>{const h=fluxHist[name];
   let mean=0;for(let i=0;i<h.length;i++)mean+=h[i];mean/=Math.max(1,h.length);
   h.push(f);if(h.length>90)h.shift();
   const thr=Math.max(floor,mean*1.40+0.008);
   if(f>thr&&now-lastBandOnset[name]>refract){lastBandOnset[name]=now;A.onsets[name]++;
     return clamp(0.45+(f-thr)*2.6,0.45,1.25);}return 0;};
 const kickOn=detect('kick',fKick,0.040,0.17);
 const snareOn=detect('snare',fSnare,0.028,0.11);
 const hatOn=detect('hat',fHat,0.020,0.065);
 if(kickOn)A.kickPulse=Math.max(A.kickPulse,kickOn);
 if(snareOn){A.accent=Math.max(A.accent,snareOn);if(A.section==='BUILD')A.buildProg=clamp(A.buildProg+0.012,0,1);}
 if(hatOn){A.hatPulse=Math.max(A.hatPulse,hatOn);if(A.section==='BUILD')A.buildProg=clamp(A.buildProg+0.006,0,1);}
 A.kickPulse*=Math.exp(-dt*9);A.accent*=Math.exp(-dt*11);A.hatPulse*=Math.exp(-dt*17);
 A.pulse=A.kickPulse;
 const kickEnv=A.kickBand;
 const registerBeat=()=>{ lastOnset=now;
   beatTimes.push(now); if(beatTimes.length>24)beatTimes.shift();
   if(beatTimes.length>4){ const iv=[];for(let i=1;i<beatTimes.length;i++)iv.push(beatTimes[i]-beatTimes[i-1]);
     iv.sort((a,b)=>a-b); const med=iv[iv.length>>1];
     if(med>0.25&&med<1.2)A.bpm=lerp(A.bpm,clamp(60/med,70,220),0.25); }
   A.beatIdx++;
   // pre-drop blackout: BUILD matured, this is beat 4 of the bar -> go dark for
   // exactly one beat, release on the downbeat (see release check below).
   if(A.section==='BUILD'&&A.buildProg>=0.78&&A.beatIdx%4===3&&!A.preDrop&&now-lastBlackout>6){
     A.preDrop=true;blackoutTargetBeat=A.beatIdx+1;blackoutStart=now;lastBlackout=now;}
   if(A.beatIdx%4===0)onBar(); };
 if(kickOn&&now-lastOnset>0.22)registerBeat();
 else if(flux>0.16&&now-lastOnset>0.30&&kickEnv>0.35)registerBeat(); // fallback: smeared low end
 A.kick=clamp(kickEnv*1.2,0,1.3)* (0.35+0.65*A.pulse+0.3);
 A.snare=A.accent; A.hat=A.hatPulse;
 const beatDur=60/A.bpm; A.beat=clamp((now-lastOnset)/beatDur,0,1.5);
 A.phase=A.beatIdx*Math.PI/2 + A.beat*Math.PI/2;
 // section estimate
 rmsPeak=Math.max(rms,rmsPeak*Math.exp(-dt*2.0));
 const energy=clamp((rmsPeak-0.04)*3.4,0,1.15); A.intensity=lerp(A.intensity,energy,1-Math.exp(-dt*1.6));
 dropCool-=dt;
 if(A.section==='BUILD')buildT+=dt;else buildT=0;
 // while a BUILD is maturing, hold the DROP transition so the pre-drop
 // blackout can land on the last beat; release forces the drop on the downbeat.
 const buildHold=A.section==='BUILD'&&A.buildProg>0.18&&buildT<9;
 if(A.intensity>0.68&&A.bass>0.50&&dropCool<=0&&A.section!=='DROP'&&!buildHold){ setSection('DROP',5);
   A.explode=1;A.whiteFlash=0.95;dropCool=8;A.buildProg=0; if(S.autoPal)S.pal=(S.pal+1)%PALETTES.length; }
 else if(A.section==='DROP'&&A.intensity<0.42)setSection('BREAK',2);
 else if(A.intensity<0.30&&A.section!=='BUILD')setSection('BREAK',2);
 else if((A.centroid>0.32&&A.intensity>0.45&&A.section!=='DROP')||buildHold||(A.section==='BUILD'&&A.intensity>0.28)){
   setSection('BUILD',3);A.buildProg=clamp(A.buildProg+dt/5,0,1);}
 else if(A.section!=='DROP'){ // hysteresis: BREAK holds until intensity recovers
   if(A.section==='BREAK'&&A.intensity<0.38){/* stay */}
   else if(A.section==='GROOVE'&&A.intensity>0.44){/* stay */}
   else setSection(A.intensity>0.50?'GROOVE':'INTRO',A.intensity>0.50?1:0);
   A.buildProg=Math.max(0,A.buildProg-dt/3);}
 // pre-drop blackout envelope + downbeat release
 if(A.preDrop&&(A.beatIdx>=blackoutTargetBeat||now-blackoutStart>(60/A.bpm)*1.35+0.15)){
   A.preDrop=false;
   if(A.intensity>0.48||A.bass>0.42){setSection('DROP',5);A.explode=1;A.whiteFlash=0.95;
     dropCool=8;A.buildProg=0;if(S.autoPal)S.pal=(S.pal+1)%PALETTES.length;}
   else{setSection(A.intensity>0.4?'GROOVE':'BREAK',A.intensity>0.4?1:2);A.buildProg=0;}}
 A.blackout=lerp(A.blackout,A.preDrop?1:0,1-Math.exp(-dt/(A.preDrop?0.028:0.045)));
 if(A.blackout<0.002&&!A.preDrop)A.blackout=0;
 // visual phase: BUILD accelerates pattern motion up to +85%
 A.buildSpeed=A.section==='BUILD'?1+0.85*A.buildProg:A.section==='DROP'?1.12:1;
 if(!vPhaseInit){A.vPhase=A.phase;vPhaseInit=true;}
 A.vPhase+=dt*(A.bpm/60)*(Math.PI/2)*A.buildSpeed;
 A.explode*=Math.exp(-dt*2.2); A.whiteFlash*=Math.exp(-dt*7);
 A.flash=lerp(A.flash,clamp(0.12+0.95*A.loud+0.45*A.pulse,0,1.35),1-Math.exp(-dt*8));
 // genre estimate (coarse port: BPM + band shares)
 const bpm=A.bpm;
 A.genre = bpm>=175?'UPTEMPO':bpm>=162?'GABBER':bpm>=152?(A.screech>0.35?'RAW':'HARDSTYLE')
  :bpm>=144?'HARDSTYLE':bpm>=138?(A.mid>A.bass?'TRANCE':'HARD TECHNO')
  :bpm>=132?'TECHNO':bpm>=126?(A.mid>0.5?'PROGRESSIVE':'BIGROOM')
  :bpm>=120?'HOUSE':bpm>=100?'DUBSTEP':'DNB';
}
function setSection(name,idx){ if(A.section!==name){A.section=name;A.secIdx=idx;} }
let beatsSincePat=0; const patHist=[];
function onBar(){ beatsSincePat+=4; const period=A.section==='DROP'?2:4;
 if(S.autoPat&&beatsSincePat>=period&&!(A.section==='BUILD'&&A.buildProg>0.72))switchPattern(); }
function switchPattern(manual){ beatsSincePat=0;
 // weighted lottery: recency-decayed avoidance (last 12), family avoidance,
 // section fit is a hard filter, DROP favours the 32-64 drop variants.
 const weights=new Float64Array(71);let total=0;
 for(let p=0;p<71;p++){ if(!(SECTIONS[p]&(1<<A.secIdx)))continue;
   let w=1;
   const hi=patHist.lastIndexOf(p);
   if(hi>=0){const d=patHist.length-1-hi; // 0 = most recent
     w*=0.03+0.97*(1-Math.exp(-d/3.5));}
   if(p===S.pattern)w*=0.02;
   if(patHist.length&&FAMILY[patHist[patHist.length-1]]===FAMILY[p])w*=0.35;
   if(patHist.length>1&&FAMILY[patHist[patHist.length-2]]===FAMILY[p])w*=0.7;
   if(A.section==='DROP'&&p>=32)w*=1.8;
   if(p>=65)w*=A.section==='DROP'?1.35:1.15; // geometric figures
   if(A.section==='BUILD'&&(FAMILY[p]===0||FAMILY[p]===10))w*=1.3;
   if(A.section==='BREAK')w*=1.25-MAXLIT[p];
   w*=0.7+MAXLIT[p]*A.intensity;
   weights[p]=w;total+=w; }
 let best=S.pattern;
 if(total>0){let r=Math.random()*total;
   for(let p=0;p<71;p++){r-=weights[p];if(r<=0&&weights[p]>0){best=p;break;}}}
 S.pattern=best; patHist.push(best); if(patHist.length>16)patHist.shift(); }

// ---------- renderer: three.js WebGL2 + HDR UnrealBloom ----------
const renderer=new THREE.WebGLRenderer({canvas:$('cv'),antialias:false,powerPreference:'high-performance'});
renderer.toneMapping=THREE.ACESFilmicToneMapping; renderer.toneMappingExposure=1.15;
const scene=new THREE.Scene(); scene.background=new THREE.Color(0x000000);
let aspect=16/9;
const camera=new THREE.OrthographicCamera(-aspect,aspect,1,-1,-10,10);
const composer=new EffectComposer(renderer,new THREE.WebGLRenderTarget(innerWidth,innerHeight,{type:THREE.HalfFloatType}));
composer.addPass(new RenderPass(scene,camera));
// HDR chain: HalfFloat RT -> additive scene -> bloom (threshold 0.32 so beam
// crossings, where additive HDR values sum past ~2, bloom hardest) -> TAA
// resolve -> OutputPass (ACES tone mapping + sRGB).
const bloom=new UnrealBloomPass(new THREE.Vector2(innerWidth,innerHeight),0.5,0.34,0.50);
composer.addPass(bloom);
// Temporal AA: history blend (alpha 0.25) with 3x3 neighbourhood clamp
// (thin-line flicker -38% measured; jitter without reprojection was worse).
class TAAResolvePass extends Pass{
 constructor(){super();
  const mk=()=>new THREE.WebGLRenderTarget(2,2,{type:THREE.HalfFloatType,
    minFilter:THREE.LinearFilter,magFilter:THREE.LinearFilter,depthBuffer:false});
  this.history=[mk(),mk()];this.histIdx=0;this.valid=false;this.alpha=0.25;
  this.material=new THREE.ShaderMaterial({depthTest:false,depthWrite:false,
   uniforms:{tCur:{value:null},tHist:{value:null},uAlpha:{value:1},uTexel:{value:new THREE.Vector2(1,1)}},
   vertexShader:`varying vec2 vUv;void main(){vUv=uv;gl_Position=vec4(position.xy,0.,1.);}`,
   fragmentShader:`precision highp float;varying vec2 vUv;
    uniform sampler2D tCur,tHist;uniform float uAlpha;uniform vec2 uTexel;
    void main(){vec3 cur=texture2D(tCur,vUv).rgb;
     vec3 mn=cur,mx=cur;
     for(int x=-1;x<=1;x++)for(int y=-1;y<=1;y++){
       vec3 c=texture2D(tCur,vUv+vec2(float(x),float(y))*uTexel).rgb;
       mn=min(mn,c);mx=max(mx,c);}
     mn=mix(mn,cur,0.35);mx=mix(mx,cur,0.35); // shrink clamp: no bright dilation
     vec3 hist=clamp(texture2D(tHist,vUv).rgb,mn,mx);
     vec3 col=mix(hist,cur,uAlpha);
     float lum=dot(col,vec3(0.299,0.587,0.114));
     col+=col*smoothstep(1.0,2.6,lum)*0.10; // intersection highlight boost
     gl_FragColor=vec4(col,1.0);}`});
  this.fsQuad=new FullScreenQuad(this.material);}
 setSize(w,h){this.history.forEach(t=>t.setSize(w,h));
  this.material.uniforms.uTexel.value.set(1/Math.max(w,1),1/Math.max(h,1));this.valid=false;}
 reset(){this.valid=false;}
 render(renderer,writeBuffer,readBuffer){
  const u=this.material.uniforms,next=this.history[1-this.histIdx];
  u.tCur.value=readBuffer.texture;u.tHist.value=this.history[this.histIdx].texture;
  u.uAlpha.value=this.valid?this.alpha:1;
  renderer.setRenderTarget(next);this.fsQuad.render(renderer);
  u.tCur.value=next.texture;u.uAlpha.value=1;
  renderer.setRenderTarget(this.renderToScreen?null:writeBuffer);this.fsQuad.render(renderer);
  this.histIdx=1-this.histIdx;this.valid=true;}}
const taa=new TAAResolvePass(); if(params.has('notaa'))taa.alpha=1;
composer.addPass(taa); composer.addPass(new OutputPass());
function resize(){ const dpr=Math.min(devicePixelRatio||1,2)*S.renderScale;
 renderer.setPixelRatio(dpr); renderer.setSize(innerWidth,innerHeight);
 composer.setPixelRatio(dpr); composer.setSize(innerWidth,innerHeight);
 aspect=innerWidth/innerHeight; (typeof fsQuads!=='undefined'?fsQuads:[]).forEach(m=>m.scale.set(aspect,1,1)); camera.left=-aspect;camera.right=aspect;camera.updateProjectionMatrix(); }
addEventListener('resize',resize); resize();

const quadGeo=new THREE.PlaneGeometry(1,1);
function instanced(count,vert,frag){ const g=new THREE.InstancedBufferGeometry();
 g.index=quadGeo.index; g.attributes.position=quadGeo.attributes.position; g.attributes.uv=quadGeo.attributes.uv;
 g.instanceCount=count;
 const m=new THREE.ShaderMaterial({vertexShader:vert,fragmentShader:frag,transparent:true,
  blending:THREE.AdditiveBlending,depthWrite:false,depthTest:false});
 const mesh=new THREE.Mesh(g,m); mesh.frustumCulled=false; scene.add(mesh); return mesh; }
const BEAM_VERT=`attribute vec2 aOrigin;attribute float aAngle;attribute float aLen;
attribute float aWidth;attribute float aTint;attribute float aInten;attribute float aSeg;
uniform vec3 uDom;uniform vec3 uAcc;uniform float uTaper;
varying vec2 vUv;varying vec3 vCol;varying float vI;varying float vSeg;
void main(){vUv=uv;vCol=aTint<0.5?uDom:(aTint<1.5?uAcc:vec3(1.0));vI=aInten;vSeg=aSeg;
 vec2 dir=vec2(cos(aAngle),sin(aAngle)); vec2 nor=vec2(-dir.y,dir.x);
 float taper=aSeg>0.5?1.0:1.0-uTaper*pow(uv.x,1.35); // geo segments: no taper
 vec2 p=aOrigin+dir*(uv.x*aLen)+nor*((uv.y-0.5)*aWidth*taper);
 gl_Position=projectionMatrix*modelViewMatrix*vec4(p,0.,1.);}`;
const BEAM_FRAG=`precision highp float;varying vec2 vUv;varying vec3 vCol;varying float vI;varying float vSeg;
void main(){float d=abs(vUv.y-0.5)*2.0;
 float core=exp(-d*d*30.0),mid=exp(-d*d*6.0),halo=exp(-d*d*1.6);
 float fade=vSeg>0.5?smoothstep(0.0,0.012,vUv.x)*(1.0-smoothstep(0.985,1.0,vUv.x)*0.25)
   :(1.0-vUv.x*0.55)*smoothstep(0.0,0.03,vUv.x)*(1.0-smoothstep(0.85,1.0,vUv.x)*0.85);
 vec3 col=vCol*(mid*1.15+halo*0.45)+mix(vCol,vec3(1.0),0.03)*core*1.3;
 float lum=dot(col,vec3(0.299,0.587,0.114));col=mix(vec3(lum),col,1.9);
 gl_FragColor=vec4(max(col,0.0)*fade*vI,1.0);}`;
const NBEAM=48;
const beams=instanced(NBEAM,BEAM_VERT,BEAM_FRAG);
const bOrigin=new Float32Array(NBEAM*2),bAngle=new Float32Array(NBEAM),bLen=new Float32Array(NBEAM),
 bWidth=new Float32Array(NBEAM),bColor=new Float32Array(NBEAM*3),bInten=new Float32Array(NBEAM),bSeg=new Float32Array(NBEAM);
function addAttr(mesh,name,arr,size){ const a=new THREE.InstancedBufferAttribute(arr,size);
 a.setUsage(THREE.DynamicDrawUsage); mesh.geometry.setAttribute(name,a); return a; }
const bAttrs={o:addAttr(beams,'aOrigin',bOrigin,2),a:addAttr(beams,'aAngle',bAngle,1),
 l:addAttr(beams,'aLen',bLen,1),w:addAttr(beams,'aWidth',bWidth,1),
 c:addAttr(beams,'aTint',bColor,1),i:addAttr(beams,'aInten',bInten,1),s:addAttr(beams,'aSeg',bSeg,1)};
beams.material.uniforms={uDom:{value:new THREE.Vector3()},uAcc:{value:new THREE.Vector3()},uTaper:{value:0.72}};
const sheets=instanced(6,BEAM_VERT,`precision highp float;varying vec2 vUv;varying vec3 vCol;varying float vI;varying float vSeg;
void main(){float d=abs(vUv.y-0.5)*2.0;float body=pow(max(0.0,1.0-d),1.6);
 float edge=exp(-pow((d-0.92)*6.0,2.0));
 float fade=(1.0-vUv.x*0.35)*smoothstep(0.0,0.05,vUv.x);
 gl_FragColor=vec4(vCol*(body*0.30+edge*0.8)*fade*vI,1.0);}`);
sheets.material.uniforms={uDom:{value:new THREE.Vector3()},uAcc:{value:new THREE.Vector3()},uTaper:{value:0.35}};
const sOrigin=new Float32Array(12),sAngle=new Float32Array(6),sLen=new Float32Array(6),
 sWidth=new Float32Array(6),sColor=new Float32Array(18),sInten=new Float32Array(6),sSeg=new Float32Array(6);
const sAttrs={o:addAttr(sheets,'aOrigin',sOrigin,2),a:addAttr(sheets,'aAngle',sAngle,1),
 l:addAttr(sheets,'aLen',sLen,1),w:addAttr(sheets,'aWidth',sWidth,1),
 c:addAttr(sheets,'aTint',sColor,1),i:addAttr(sheets,'aInten',sInten,1),s:addAttr(sheets,'aSeg',sSeg,1)};

// bars
const NB=128;
const barsMesh=instanced(NB,`attribute float aH;attribute float aX;attribute float aPeak;
varying vec2 vUv;varying float vH;varying float vPeak;
void main(){vUv=uv;vH=aH;vPeak=aPeak;
 float w=2.0*${'1.0'}; vec2 p=vec2(aX+(uv.x-0.5)*0.024, -1.0+uv.y*2.0);
 gl_Position=projectionMatrix*modelViewMatrix*vec4(p,0.,1.);}`,
`precision highp float;varying vec2 vUv;varying float vH;varying float vPeak;
uniform vec3 uDom;uniform vec3 uAcc;uniform int uPreset;uniform float uGain;
vec3 traffic(float t){ // saturation-100 stops, yellow narrow, red low
 vec3 c=mix(vec3(0,1,0),vec3(0.62,1,0),smoothstep(0.16,0.31,t));
 c=mix(c,vec3(1,1,0),smoothstep(0.31,0.45,t));
 c=mix(c,vec3(1,0.5,0),smoothstep(0.45,0.56,t));
 c=mix(c,vec3(1,0,0),smoothstep(0.56,0.68,t)); return c;}
void main(){float y=vUv.y; if(y>vH && abs(y-vPeak)>0.006) discard;
 float t=clamp(y,0.0,1.0); vec3 col;
 if(uPreset==1)col=traffic(t);
 else if(uPreset==2)col=mix(vec3(0,0.25,0.02),vec3(0,1,0.15),t);
 else if(uPreset==3)col=mix(vec3(0,0.2,0.35),vec3(0,0.95,1),t);
 else if(uPreset==4)col=mix(vec3(0.3,0,0.35),vec3(1,0,0.85),t);
 else if(uPreset==5)col=vec3(0.35+0.65*t);
 else if(uPreset==6)col=mix(vec3(0.35,0.05,0),vec3(1,0.55,0),t);
 else if(uPreset==7)col=mix(vec3(0.05,0.2,1),vec3(0.65,0.1,1),t);
 else col=mix(uDom*0.25,uDom,t*0.7)+uAcc*smoothstep(0.75,1.0,t)*0.6;
 float cap=smoothstep(vH,vH-0.02,y)*0.5+0.5;
 float side=0.75+0.25*sin(vUv.x*3.14159);
 gl_FragColor=vec4(col*cap*side*uGain,1.0);}`);
const barH=new Float32Array(NB),barX=new Float32Array(NB),barPeak=new Float32Array(NB);
for(let i=0;i<NB;i++)barX[i]=(-0.98+1.96*i/(NB-1))*1.78;
const barAttrs={h:addAttr(barsMesh,'aH',barH,1),x:addAttr(barsMesh,'aX',barX,1),p:addAttr(barsMesh,'aPeak',barPeak,1)};
barsMesh.material.uniforms={uDom:{value:new THREE.Vector3()},uAcc:{value:new THREE.Vector3()},
 uPreset:{value:1},uGain:{value:1}};

// fullscreen shader quad helper (flash / ribbon / orb ring / backdrop)
const fsQuads=[];
function fsQuad(frag,uniforms){ const m=new THREE.ShaderMaterial({vertexShader:
 `varying vec2 vUv;void main(){vUv=uv;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}`,
 fragmentShader:frag,uniforms,transparent:true,blending:THREE.AdditiveBlending,depthWrite:false,depthTest:false});
 const mesh=new THREE.Mesh(new THREE.PlaneGeometry(2,2),m); mesh.frustumCulled=false;
 mesh.scale.set(aspect,1,1);fsQuads.push(mesh); scene.add(mesh); return mesh; }
const U=()=>({uTime:{value:0},uAspect:{value:aspect},uLoud:{value:0},uKick:{value:0},
 uBass:{value:0},uMid:{value:0},uHigh:{value:0},uGain:{value:1},
 uDom:{value:new THREE.Vector3()},uAcc:{value:new THREE.Vector3()},uFlash:{value:0}});
const flashMesh=fsQuad(`precision highp float;varying vec2 vUv;
uniform float uTime,uAspect,uLoud,uKick,uGain,uFlash;uniform vec3 uDom,uAcc;
float hash(vec2 p){return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453);}
float noise(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);
 return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x),f.y);}
void main(){vec2 p=vec2((vUv.x-0.5)*uAspect,vUv.y-0.5);
 vec2 c=vec2(sin(uTime*0.23)*0.35,cos(uTime*0.19)*0.18);
 float d=length(p-c); float smoke=noise(p*3.0+vec2(uTime*0.35,-uTime*0.2))*0.6
   +noise(p*7.0-vec2(uTime*0.5,0.))*0.4;
 float glow=exp(-d*d*(2.2-uKick*0.9))*(0.55+0.75*uFlash);
 vec3 col=mix(uDom,uAcc,clamp(smoke+uLoud*0.3,0.,1.))*glow;
 col+=vec3(1.0)*pow(uKick,3.0)*exp(-d*d*6.0)*0.8;
 gl_FragColor=vec4(col*uGain,1.0);}`,U());
const ribbonMesh=fsQuad(`precision highp float;varying vec2 vUv;
uniform float uTime,uAspect,uLoud,uKick,uBass,uMid,uGain;uniform vec3 uDom,uAcc;
void main(){vec2 p=vec2(vUv.x*2.-1.,vUv.y*2.-1.);
 float flow=uTime*(0.55+uLoud*0.9);
 float amp=(0.34+0.30*uBass+0.18*uKick)*(1.15-0.45*abs(p.x));
 float w1=sin(p.x*3.4-flow*2.2)*amp;
 float w2=sin(p.x*3.4-flow*2.2+3.14159)*amp*0.82;
 float twist=0.5+0.5*sin(p.x*3.4-flow*2.2);
 float d1=abs(p.y-w1),d2=abs(p.y-w2);
 float core1=exp(-d1*d1*520.0),core2=exp(-d2*d2*520.0);
 float body1=exp(-d1*d1*14.0)*(0.35+0.65*twist);
 float body2=exp(-d2*d2*14.0)*(1.0-0.65*twist);
 float smoke=exp(-pow(p.y-(w1+w2)*0.5,2.0)*3.0)*0.16;
 vec3 cyan=vec3(0.05,0.95,1.0),violet=vec3(0.62,0.15,1.0);
 float cx=smoothstep(1.0,0.15,abs(p.x));
 vec3 base=mix(cyan,violet,cx);
 vec3 col=base*(body1+body2)*0.55+mix(base,vec3(1.),0.45)*(core1+core2)*1.1;
 col+=mix(violet,cyan,abs(p.x))*smoke;
 col+=violet*exp(-pow((p.y+1.15)*1.4,2.0))*0.20*(0.6+uLoud);
 gl_FragColor=vec4(col*uGain*(0.75+0.55*uLoud+0.35*uKick),1.0);}`,U());
// haze: slow time-evolving fbm smoke behind the beams (laser modes only)
const hazeMesh=fsQuad(`precision highp float;varying vec2 vUv;
uniform float uTime,uAspect,uLoud,uKick,uGain;uniform vec3 uDom,uAcc;
float hash(vec2 p){return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453);}
float noise(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);
 return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x),f.y);}
float fbm(vec2 p){float v=0.0,a=0.55;for(int i=0;i<4;i++){v+=a*noise(p);p=p*2.03+vec2(1.7,9.2);a*=0.5;}return v;}
void main(){vec2 p=vec2((vUv.x-0.5)*uAspect,vUv.y-0.5);
 vec2 flow=vec2(uTime*0.030,-uTime*0.017);
 float warp=fbm(p*1.6-flow*1.4);
 float dens=fbm(p*2.4+flow+warp*1.3);
 float dens2=fbm(p*4.6-vec2(uTime*0.021,uTime*0.012)+warp);
 float d=pow(clamp(dens*0.75+dens2*0.45-0.28,0.0,1.0),1.6);
 float vig=exp(-dot(p,p)*0.55);
 vec3 col=mix(uDom,uAcc,clamp(warp*0.9,0.0,1.0));
 gl_FragColor=vec4(col*d*vig*(0.35+0.65*uLoud+0.5*uKick)*uGain,1.0);}`,U());
hazeMesh.renderOrder=-2;
let orbColor=[1,0.72,0.05],orbStart=0;
const orbMesh=fsQuad(`precision highp float;varying vec2 vUv;
uniform float uTime,uAspect,uLoud,uKick,uGain;uniform vec3 uDom;
float hash(vec2 p){return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453);}
float noise(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);
 return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x),f.y);}
void main(){vec2 c=vec2(0.412,0.0); // 70.6%W in NDC x
 vec2 p=vec2((vUv.x*2.-1.-c.x)*uAspect,vUv.y*2.-1.);
 float R=0.59*(1.0+0.18*clamp(uLoud,0.,1.1)+0.05*uKick);
 float r=length(p)/R; float ang=atan(p.y,p.x);
 float lobe=sin(ang*4.0+uTime*0.7)*0.045+sin(ang*7.0-uTime*0.5)*0.02;
 float inner=0.885+lobe*(0.5+uLoud);
 float ring=exp(-pow((r-1.0)*11.0,2.0))*1.15+exp(-pow((r-1.0)*4.5,2.0))*0.28;
 float rim=smoothstep(inner-0.06,inner+0.02,r)*(1.0-smoothstep(1.0,1.06,r));
 // dot membrane: regular lattice, Perlin-displaced, swept
 vec2 g=p/R*26.0; float rot=0.314; g=mat2(cos(rot),-sin(rot),sin(rot),cos(rot))*g;
 float disp=noise(g*0.16+vec2(uTime*0.35,uTime*0.12))-0.5;
 vec2 cell=fract(g+disp*2.4)-0.5;
 float dot_=smoothstep(0.30,0.10,length(cell));
 float membrane=dot_*smoothstep(1.0,inner-0.15,r)* (0.25+1.5*pow(max(0.0,noise(g*0.10-vec2(uTime*0.5,0.))),2.0));
 float diag=1.0-0.35*smoothstep(0.2,1.4,(p.x-p.y));
 vec3 col=uDom*(ring+rim*0.9+membrane*0.85)*diag;
 col+=uDom*exp(-r*r*1.6)*0.05;
 gl_FragColor=vec4(col*uGain,1.0);}`,U());
// terrain + wireframe lines
function makeLines(maxSegs){ const g=new THREE.BufferGeometry();
 const pos=new Float32Array(maxSegs*6),col=new Float32Array(maxSegs*6);
 g.setAttribute('position',new THREE.BufferAttribute(pos,3).setUsage(THREE.DynamicDrawUsage));
 g.setAttribute('color',new THREE.BufferAttribute(col,3).setUsage(THREE.DynamicDrawUsage));
 const m=new THREE.LineBasicMaterial({vertexColors:true,transparent:true,blending:THREE.AdditiveBlending,depthWrite:false});
 const l=new THREE.LineSegments(g,m);l.frustumCulled=false;scene.add(l);return{l,pos,col}; }
const terrain=makeLines(46*160+45*160), wire=makeLines(42*280);
const terrHist=Array.from({length:46},(_,r)=>Float32Array.from({length:160},(_,c)=>Math.max(0,0.55*Math.sin(c*0.09+r*0.4))*Math.exp(-c/90)+0.12*Math.exp(-c/40)));let terrHead=0,terrTick=0;

// ---------- 71-pattern beam engine (port of native computeTargets) ----------
const beamState=Array.from({length:NBEAM},()=>({ox:0,oy:-1.02,ang:Math.PI/2,len:2.9,inten:0}));
function aim(ox,oy,tx,ty){return Math.atan2(ty-oy,(tx-ox)*aspect);}
function computeBeams(dt,now){ const pat=S.pattern,ph=A.vPhase,kick=A.kickPulse,inten=A.intensity;
 const drop=A.section==='DROP',brk=A.section==='BREAK';
 const stepPos=A.beatIdx+A.beat, barStep=A.beatIdx%4;
 const reserve=brk?0.22:drop?1:A.section==='BUILD'?0.35+0.65*A.buildProg:0.72;
 const buildDens=A.section==='BUILD'?0.72+0.75*A.buildProg:1; // BUILD: density ramps
 const litFrac=Math.min(MAXLIT[pat]*(0.55+0.65*A.loud)*1.15*buildDens,0.92);
 const pal=PALETTES[S.pal];
 for(let i=0;i<NBEAM;i++){ const group=i<20?0:i<40?1:2, gi=group<2?i%20:(i-40)%8;
  const fx=group<2?-0.92+1.84*gi/19:0, fy=group===2?-0.8+1.6*gi/7:0;
  const side=i<44?-1:1;
  let T={ox:group===2?side*aspect*0.98:fx*aspect,oy:group===0?-1.02:group===1?1.02:fy,
    ang:group===0?Math.PI/2:group===1?-Math.PI/2:(side<0?0:Math.PI),len:2.7*0.92,lit:1,amp:1};
  const chase=0.5+0.5*Math.sin(ph*2-(fx+fy)*2.2);
  // v22 geometric figures (65-70): beams become exact segments.
  // Camera space is x in [-aspect,aspect], y in [-1,1], so height
  // units map 1:1 and polygons stay regular.
  const beatFloat=A.beatIdx+A.beat, barIdx=(A.beatIdx/4)|0;
  const seg=(x0,y0,x1,y1)=>{T.ox=x0;T.oy=y0+0.02;
    T.ang=Math.atan2(y1-y0,x1-x0);T.len=Math.hypot(x1-x0,y1-y0);T.lit=1;};
  const vtx=(cx,cy,r,a)=>[cx+r*Math.cos(a),cy+r*Math.sin(a)];
  switch(pat){
   case 0:{const sp=0.16+0.16*inten+0.16*kick+A.screech*0.45;
     if(group===0)T.ang=Math.PI/2+Math.sin(ph*0.5)*0.42-fx*sp;else T.lit=0;break;}
   case 1:{const sw=Math.sin(ph*0.5)*0.22; if(gi%2||group===2)T.lit=0;
     if(group===0)T.ang=aim(T.ox,T.oy,-fx*0.92*aspect+sw*aspect,1.08);
     else if(group===1)T.ang=aim(T.ox,T.oy,-fx*0.92*aspect-sw*aspect,-1.08);break;}
   case 2:{const tg=0.35+0.65*A.buildProg;T.ang=aim(T.ox,T.oy,0,0.05);
     T.ang+=(fx>=0?1:-1)*(1-tg)*0.3-kick*0.05;T.len=1.7+1.1*A.buildProg;T.amp=0.75+0.55*A.buildProg;break;}
   case 3:{if(group===2){T.oy=fy+Math.sin(ph*0.5+(gi%4)*0.55)*0.1;}else T.lit=0;T.amp=0.8;break;}
   case 4:{T.lit=i%3===0?1:0;const a=ph*0.5+i*TAU/NBEAM;
     T.ox=Math.cos(a)*0.42;T.oy=0.04+Math.sin(a)*0.38;T.ang=a;T.len=1.25+0.45*kick;break;}
   case 5:{if(group===2)T.lit=0;const w=Math.sin(ph+fx*1.6)*0.45;
     if(group===0)T.ang=Math.PI/2+w;else{T.ang=-Math.PI/2+Math.sin(ph+fx*1.6+Math.PI)*0.45;T.amp=0.45;}break;}
   case 6:{if(i%2)T.lit=0;T.ox=0;T.oy=0.02;T.ang=ph*0.25+i*TAU/NBEAM;
     T.len=0.85+1.35*A.buildProg+0.35*kick;T.amp=0.65+0.7*A.buildProg;break;}
   case 7:{if(group===2)T.lit=0;const sw=Math.sin(ph*0.5)*0.5;
     if(group===0)T.ang=Math.PI/2+sw-fx*0.25;else{T.ang=-Math.PI/2-sw+fx*0.25;T.amp=0.6;}break;}
   case 8:{if(group===2||Math.abs(fx)<0.22)T.lit=0;
     const open=0.08+0.34*kick+A.screech*0.28+0.25*(0.5+0.5*Math.sin(ph));
     if(group===0)T.ang=Math.PI/2-fx*open;else if(group===1){T.ang=-Math.PI/2+fx*open;T.amp=0.6;}break;}
   case 9:{if(group===2)T.lit=0;const mine=(fx<0)===(barStep%2===0),dir=fx<0?1:-1;
     if(group===0)T.ang=Math.PI/2+dir*(mine?0.55:0.12)+fx*0.3;
     else{T.ang=-Math.PI/2-dir*(mine?0.55:0.12)+fx*0.3;T.amp=0.55;}T.amp*=mine?1.15:0.35;break;}
   case 10:{if(group===2)T.lit=0;let saw=((fx+1)*1.5-stepPos*0.25)%1;if(saw<0)saw+=1;
     const tilt=(Math.floor(saw*4)/3-0.5)*1.45;
     if(group===0)T.ang=Math.PI/2+tilt;else{T.ang=-Math.PI/2-tilt;T.amp=0.55;}T.amp*=0.75+0.7*kick;break;}
   case 11:{if(group===2)T.lit=0;const scan=Math.sin(ph*0.5)*0.62;
     if(Math.abs(fx-scan)>0.42)T.lit=0;if(group===1)T.amp=0.5;break;}
   case 12:{if(group!==0)T.lit=0;T.ang=Math.PI/2+Math.sin(ph+fx*4.2)*0.22;
     T.oy=-1.02+0.04*Math.sin(ph+fx*4.2+1.57);break;}
   case 13:{if(group!==0)T.lit=0;const tri=2*Math.abs(2*((stepPos/4)%1)-1)-1;
     T.ang=aim(T.ox,T.oy,tri*0.85*aspect,0.55+0.3*Math.sin(ph));T.amp=0.75+0.55*kick;break;}
   case 14:{if(group!==0)T.lit=0;const apex=[-0.62,0,0.62][Math.min(2,(gi*3/20)|0)];
     T.ang=aim(T.ox,T.oy,apex*aspect,0.82)+Math.sin(ph*0.5)*0.04;break;}
   case 15:{if(group===0){if(gi%3)T.lit=0;}else if(group===1){if(gi%3!==1)T.lit=0;T.amp=0.6;}
     else{T.lit=(gi%4===0||gi%4===3)?1:0;T.amp=0.75;}T.ang+=Math.sin(ph*0.5)*0.05;break;}
   case 16:{T.lit=(group===0&&gi>=7&&gi<=12)?1:0;
     T.ang=Math.PI/2+Math.sin(ph*0.5)*0.8+(gi-9.5)*0.035;T.amp=0.85+0.5*kick;break;}
   case 17:{if(group===2||(gi>=6&&gi<=13))T.lit=0;const tx=(fx<0?0.98:-0.98)*aspect;
     if(group===0)T.ang=aim(T.ox,T.oy,tx,1.08);else if(group===1)T.ang=aim(T.ox,T.oy,tx,-1.08);break;}
   case 18:{if(group!==2)T.lit=0;const row=gi%4;
     T.oy=-0.66+row*0.44+(((barStep+row)%4)-1.5)*0.07+kick*0.03;T.len=1.15*aspect;T.amp=0.85;break;}
   case 19:{if(group===2)T.lit=0;const cg=(gi/5)|0,act=cg===barStep||cg===(barStep+1)%4;
     if(group===1)T.amp=0.45;T.amp*=act?1.2:0.22;T.len*=act?1:0.62;break;}
   case 20:{if(group===2)T.lit=0;const tilt=[-0.9,0.45,-0.35,0.75][((A.beatIdx/4)|0)%4];
     if(group===0)T.ang=Math.PI/2+tilt;else{T.ang=-Math.PI/2+tilt;T.amp=0.55;}T.len*=0.82+0.3*kick;break;}
   case 21:{if(group!==2)T.lit=0;const mine=(side<0)===(barStep%2===0);
     const sp=0.25+0.45*kick+A.screech*0.3;
     T.ang=(side<0?0:Math.PI)+fy*sp*(side<0?1:-1);T.amp=mine?1.25:0.45;break;}
   case 22:{if(group===2)T.lit=0;const sp=0.18+0.22*inten;
     if(group===0)T.ang=Math.PI/2-fx*sp;else T.ang=-Math.PI/2+fx*sp;
     T.len=1.55+0.55*kick+0.35*A.buildProg;break;}
   case 23:{if(group===2)T.lit=0;const st=Math.floor((fx+1)*4)/3.5-0.57;
     const climb=((stepPos%4)/4)*0.5-0.25;
     if(group===0)T.ang=Math.PI/2+st+climb;else{T.ang=-Math.PI/2-st-climb;T.amp=0.55;}break;}
   case 24:{if(group===2)T.lit=0;const on=barStep===0?fx<0:barStep===1?fx>=0:barStep===2?true:Math.abs(fx)<0.3;
     T.ang=(group===0?Math.PI/2:-Math.PI/2)-fx*0.35*(group===0?1:-1);
     T.amp=on?1.25:0.06;if(group===1)T.amp*=0.6;break;}
   case 25:{if(group===2)T.lit=0;const tooth=gi%2?1:-1;
     if(group===0)T.ang=Math.PI/2+tooth*(0.35+0.3*kick);
     else{T.ang=-Math.PI/2-tooth*(0.35+0.3*kick);T.amp=0.6;}break;}
   case 26:{if(group===2)T.lit=0;const local=((stepPos*0.25+(fx+1)*0.5)%1+1)%1;
     const fall=Math.sin(local*Math.PI)*0.85;
     if(group===0)T.ang=Math.PI/2+fall-0.42;else{T.ang=-Math.PI/2-fall+0.42;T.amp=0.5;}break;}
   case 27:{if(group===2)T.lit=0;const fall=((stepPos*0.5+(fx+1))%2+2)%2;
     T.oy=group===0?-1.02:1.02;T.ang=(group===0?Math.PI/2:-Math.PI/2)+0.62;
     T.amp=(0.4+0.6*Math.max(0,1-Math.abs(fall-1)))*(0.7+0.5*A.hat);break;}
   case 28:{if(group!==0)T.lit=0;const bt=(stepPos%2)/2;
     const tx=(bt*2-1)*0.85*aspect,ty=-0.2+Math.sin(bt*Math.PI)*0.9;
     T.ang=aim(T.ox,T.oy,tx,ty);T.amp=0.8+0.5*kick;break;}
   case 29:{if(group===2)T.lit=0;const seam=0.10+0.28*kick;
     if(Math.abs(fx)<seam)T.lit=0;const dir=fx<0?-1:1;
     if(group===0)T.ang=Math.PI/2+dir*(0.25+0.4*kick);else{T.ang=-Math.PI/2-dir*(0.25+0.4*kick);T.amp=0.6;}break;}
   case 30:{const arm=i%4,along=((i/4)|0)%6;if(along>4)T.lit=0;
     T.ox=0;T.oy=0.02;T.ang=Math.floor(stepPos)*Math.PI/4+kick*0.16+arm*Math.PI/2+(along-2)*0.05;
     T.len=1.1+along*0.28;T.amp=1.1;break;}
   case 31:{if(group===2)T.lit=0;const inner=gi>=5&&gi<=14;
     const sp=inner?0.16+0.1*kick:0.55-0.25*kick;
     if(group===0)T.ang=Math.PI/2-fx*sp;else{T.ang=-Math.PI/2+fx*sp;T.amp=0.6;}break;}

   case 65:{ // GEO POLYGON: sides step 3->8 per beat, 4 rings + diagonals
     const n=3+(A.beatIdx%6), rot=ph*0.25+kick*0.14-Math.PI/2;
     const pulseR=1+0.10*kick+0.06*A.kick, radii=[0.86,0.68,0.50,0.32];
     if(i<4*n){const ring=(i/n)|0,j=i%n,dir=ring%2?-1:1;
       const r=radii[ring]*pulseR*(1+0.03*Math.sin(ph*2-ring*1.1));
       const rr=rot*dir+ring*0.22;
       seg(...vtx(0,0,r,rr+j*TAU/n),...vtx(0,0,r,rr+(j+1)*TAU/n));
       T.col=ring%2?1:0;T.amp*=1-0.13*ring;
       if(j===A.beatIdx%n)T.amp*=1+0.9*A.hatPulse;
     }else if(i<5*n&&n>=4){const j=i-4*n,r=radii[0]*pulseR;
       seg(...vtx(0,0,r,rot+j*TAU/n),...vtx(0,0,r,rot+(j+2)*TAU/n));
       T.col=1;T.amp*=0.50+0.45*A.accent;
     }else T.lit=0;
     if(brk)T.amp*=0.35;break;}
   case 66:{ // GEO STAR: {n/k} one-stroke drawing over a ghost
     const vars=[[5,2],[8,3],[7,3],[9,4]],v=vars[((A.beatIdx/8)|0)%4];
     const n=v[0],k=v[1],scales=[0.88,0.64,0.42];
     const prog=(beatFloat%2)/2;
     if(i<3*n){const copy=(i/n)|0,j=i%n,dir=copy%2?-1:1;
       const rot=dir*(ph*0.25+kick*0.10)-Math.PI/2+copy*0.35;
       const r=scales[copy]*(1+0.09*kick);
       let [x0,y0]=vtx(0,0,r,rot+j*TAU/n);
       let [x1,y1]=vtx(0,0,r,rot+((j+k)%n)*TAU/n);
       const cp=(prog+copy*0.34)%1,f=clamp(cp*n-j,0,1);
       if(f<=0)T.amp*=0.13;
       else{x1=x0+(x1-x0)*f;y1=y0+(y1-y0)*f;
         if(f<1)T.amp*=1.55+0.8*A.hatPulse;}
       seg(x0,y0,x1,y1);T.col=copy===1?1:0;T.amp*=1-0.16*copy;
     }else T.lit=0;
     if(brk)T.amp*=0.35;break;}
   case 67:{ // GEO CONCENTRIC: 6 counter-rotating nested polygons
     const n=[6,8,5,6][barIdx%4];
     if(i<6*n){const ring=(i/n)|0,j=i%n,dir=ring%2?-1:1;
       const r=(0.88-0.14*ring)*(1+0.08*kick*(0.4+0.12*ring)
         +0.025*Math.sin(ph*2-ring*0.9));
       const rot=dir*ph*0.25*(1+0.22*ring)+ring*0.20-Math.PI/2;
       seg(...vtx(0,0,r,rot+j*TAU/n),...vtx(0,0,r,rot+(j+1)*TAU/n));
       T.col=ring%2?1:0;T.amp*=0.72+0.10*ring;
       if(ring===5)T.amp*=1+0.7*A.accent;
     }else T.lit=0;
     if(brk&&i%3)T.amp*=0.18;break;}
   case 68:{ // GEO HONEYCOMB: 7 hex cells, outward ripple
     const cell=(i/6)|0,j=i%6;
     if(cell<7){const cellR=0.30*(1+0.07*kick+0.03*Math.sin(ph));
       let cx=0,cy=0,dist=0;
       if(cell>0){const ca=(cell-1)*Math.PI/3;
         dist=1.732*cellR*1.07;cx=dist*Math.cos(ca);cy=dist*Math.sin(ca);}
       const ripple=Math.sin(ph*2-dist*5);
       const r=cellR*(1+0.13*ripple),rot=ph*0.125+Math.PI/2;
       const cr=Math.cos(rot-Math.PI/2),sr=Math.sin(rot-Math.PI/2);
       const rcx=cx*cr-cy*sr,rcy=cx*sr+cy*cr;
       seg(...vtx(rcx,rcy,r,rot+j*Math.PI/3),
           ...vtx(rcx,rcy,r,rot+(j+1)*Math.PI/3));
       T.col=cell===0?1:cell%2;
       T.amp*=0.62+0.65*Math.max(0,ripple)
         +(cell>0?0.55*A.hatPulse*Math.max(0,ripple):0.35*kick);
     }else T.lit=0;
     if(brk&&i%3)T.amp*=0.18;break;}
   case 69:{ // GEO TORUS KNOT: (2,3) knot, flowing 48-segment polyline
     const knot=t=>{const rr=(2+Math.cos(3*t))/3*0.90*(1+0.07*kick);
       const rot=ph*0.25,px=rr*Math.cos(2*t),py=rr*Math.sin(2*t);
       return[px*Math.cos(rot)-py*Math.sin(rot),
              px*Math.sin(rot)+py*Math.cos(rot),Math.sin(3*t)];};
     const t0=i*TAU/NBEAM+ph*0.5,t1=(i+1)*TAU/NBEAM+ph*0.5;
     const a=knot(t0),b=knot(t1);seg(a[0],a[1],b[0],b[1]);
     const depth=0.5+0.5*a[2];
     T.wMul=0.65+0.75*depth;
     T.col=(((i/6)|0)+A.beatIdx)%3===0?1:0;
     T.amp*=0.55+0.75*depth+0.45*A.hatPulse*depth;
     if(brk&&i%3)T.amp*=0.18;break;}
   case 70:{ // GEO LISSAJOUS: ratio steps per bar, delta morphs
     const ratios=[[3,2],[3,4],[5,4],[5,3],[4,3],[5,2]];
     const fa=ratios[barIdx%6][0],fb=ratios[barIdx%6][1];
     const delta=ph*0.75,sc=1+0.07*kick+0.04*A.kick;
     const lis=t=>[0.98*sc*Math.sin(fa*t+delta),0.84*sc*Math.sin(fb*t)];
     seg(...lis(i*TAU/NBEAM),...lis((i+1)*TAU/NBEAM));
     const frac=i/NBEAM,head=(beatFloat/2)%1;
     let dh=Math.abs(frac-head);dh=Math.min(dh,1-dh);
     T.amp*=0.80+1.15*Math.exp(-dh*dh/0.004)*(0.6+0.7*A.hatPulse);
     T.col=(((i/8)|0)+A.beatIdx)%3===0?1:0;
     if(brk&&i%3)T.amp*=0.18;break;}
   default:{ // 32-64 parametric drop variants (family-driven)
     const v=pat-32, fam=FAMILY[pat];
     const dirSign=v%2?1:-1, stride=1+(v%3);
     if(gi%stride===stride-1&&stride>1)T.lit=0.35;
     if(fam===0){ // fan variants
       const clusters=[3,4,1,2,2,2][v%6];
       const cl=Math.floor((fx+1)/2*clusters)/clusters*2-1;
       if(group===2)T.lit=0;
       const sp=0.3+0.45*kick+A.screech*0.3;
       if(group===0)T.ang=Math.PI/2+Math.sin(ph*0.5*dirSign)*0.35-(fx-cl)*sp*2.2+cl*0.3;
       else{T.ang=-Math.PI/2-Math.sin(ph*0.5*dirSign)*0.35+(fx-cl)*sp*2.2-cl*0.3;T.amp=0.6;}
     }else if(fam===1){ // crossfire
       if(group===2)T.lit=0;
       const tx=-fx*(0.6+0.4*Math.sin(ph*0.5+v))*aspect;
       if(group===0)T.ang=aim(T.ox,T.oy,tx,1.08);else if(group===1)T.ang=aim(T.ox,T.oy,tx,-1.08);
       T.amp=1.1;
     }else if(fam===8){ // wall
       if(group===2&&v%2)T.lit=0;
       const tilt=Math.sin(ph*0.5+v)*0.7;
       if(group===0)T.ang=Math.PI/2+tilt;else if(group===1){T.ang=-Math.PI/2+tilt;T.amp=0.55;}
       T.amp*=0.7+0.6*chase;
     }else if(fam===10){ // chase
       if(group!==0)T.lit=0;
       const head=((stepPos*0.5*dirSign)%2+2)%2-1;
       const d=Math.abs(fx-head); T.amp=0.15+1.3*Math.exp(-d*d*6);
       T.ang=Math.PI/2-fx*0.3+Math.sin(ph)*0.15;
     }else if(fam===14){ // split
       if(group===2)T.lit=0;const dir=fx<0?-1:1;
       const open=0.2+0.55*(0.5+0.5*Math.sin(ph+v));
       if(group===0)T.ang=Math.PI/2+dir*open;else{T.ang=-Math.PI/2-dir*open;T.amp=0.6;}
     }else if(fam===11){ // blink/step
       if(group===2)T.lit=0;
       const on=((gi+barStep*3+v)%4)<2;
       T.ang=(group===0?Math.PI/2:-Math.PI/2)+Math.sin(fx*3+ph)*0.3;
       T.amp=on?1.25:0.08; if(group===1)T.amp*=0.6;
     }else if(fam===13){ // diagonal/comet
       if(group===2)T.lit=0;
       T.ang=(group===0?Math.PI/2:-Math.PI/2)+dirSign*0.65;
       const fall=((stepPos*0.7+(fx+1)*1.5)%2+2)%2;
       T.amp=0.3+1.0*Math.exp(-Math.pow(fall-1,2)*4);
     }else{ // geo/misc: crown/arch/hourglass/bowtie/eq/crosshatch
       if(group===2)T.lit=0;
       const shape=Math.sin(fx*Math.PI*(1+v%3)+ph*0.5);
       if(group===0)T.ang=Math.PI/2+shape*0.55;else{T.ang=-Math.PI/2-shape*0.55;T.amp=0.6;}
       T.len*=0.85+0.35*Math.abs(shape);
     }
     T.amp*=1.15; break;}
  }
  // density thinning: keep litFrac of beams, deterministic hash
  const hash=((i*2654435761)>>>0)/4294967296;
  if(pat<65&&hash>litFrac*1.6)T.lit*=0.12; // geo segments stay whole
  const baseAmp=(brk?0.55:drop?1.55:A.section==='BUILD'?0.55+0.7*inten:1.05);
  // kick drives beam punch, snare/lead accent adds a secondary hit
  const target=T.lit*T.amp*baseAmp*reserve*(0.45+0.85*A.loud)
    *(0.55+0.80*A.kickPulse+0.35*A.kick+0.38*A.accent)
    *S.bright*0.155*gateF();
  const st=beamState[i], k=1-Math.exp(-dt*(pat>=65?42:14)); // geo vertices must stay joined
  st.ox=lerp(st.ox,T.ox,k);st.oy=lerp(st.oy,T.oy,k);
  let da=T.ang-st.ang; while(da>Math.PI)da-=TAU;while(da<-Math.PI)da+=TAU;
  st.ang+=da*k; st.len=lerp(st.len,T.len,k);
  st.inten=lerp(st.inten,target,1-Math.exp(-dt*(target>st.inten?22:9)));
  bOrigin[i*2]=st.ox;bOrigin[i*2+1]=st.oy;bAngle[i]=st.ang;bLen[i]=st.len;
  bWidth[i]=(0.07+0.03*kick+0.014*A.accent)*(drop?1.35:brk?0.72:1)*(0.75+0.55*A.loud)*(pat>=65?0.56*(T.wMul||1):1);
  bColor[i]=T.col!==undefined?T.col:(hash<0.70?0:hash<0.95?1:2);
  bInten[i]=st.inten; bSeg[i]=pat>=65?1:0;
 }
 Object.values(bAttrs).forEach(a=>a.needsUpdate=true);
 beams.material.uniforms.uDom.value.set(...pal.dom);beams.material.uniforms.uAcc.value.set(...pal.acc);
 sheets.material.uniforms.uDom.value.set(...pal.dom);sheets.material.uniforms.uAcc.value.set(...pal.acc);
 // sheets: 6, pattern-dependent
 for(let i=0;i<6;i++){ const side=i<3?-1:1,row=i%3;
  sOrigin[i*2]=side*aspect;sOrigin[i*2+1]=-0.66+row*0.66+Math.sin(ph*0.5+row)*0.08;
  sAngle[i]=side<0?0:Math.PI; sLen[i]=aspect*1.7; sWidth[i]=0.5+0.3*A.loud;
  sColor[i]=i%2?1:0;
  const sheetOn=(pat===3||pat===11||pat===18||pat===12)?1:0.05;
  sInten[i]=sheetOn*reserve*gateF()*S.bright*0.17*(0.5+A.kickPulse+0.4*A.accent); }
 Object.values(sAttrs).forEach(a=>a.needsUpdate=true);
}

// ---------- mode updates ----------
function setU(mesh,now){ const u=mesh.material.uniforms,pal=PALETTES[S.pal];
 u.uTime.value=now;u.uAspect.value=aspect;u.uLoud.value=A.loud;u.uKick.value=A.kickPulse;
 u.uBass.value=A.bass;u.uMid.value=A.mid;u.uHigh.value=A.high;
 u.uGain.value=S.bright*0.42*gateF();
 u.uDom.value.set(...pal.dom);u.uAcc.value.set(...pal.acc);
 if(u.uFlash)u.uFlash.value=A.flash+0.55*A.hatPulse+0.3*A.accent; } // hat->flash
function updateBars(){ const pal=PALETTES[S.pal];
 for(let i=0;i<NB;i++){ barH[i]=clamp(Math.pow(A.bars[i],0.8)*1.05,0.004,0.99); barPeak[i]=clamp(A.barPeak[i]*0.92,0,0.99); }
 Object.values(barAttrs).forEach(a=>a.needsUpdate=true);
 const u=barsMesh.material.uniforms;u.uDom.value.set(...pal.dom);u.uAcc.value.set(...pal.acc);
 u.uPreset.value=S.barCol;u.uGain.value=S.bright*0.42*gateF(); }
function updateTerrain(now){ if(true){ terrHead=(terrHead+1)%46;
  for(let c=0;c<160;c++){const pos=c/159*127,i0=Math.floor(pos),f=pos-i0;
   terrHist[terrHead][c]=lerp(A.bars[i0],A.bars[Math.min(127,i0+1)],f);} }
 let n=0;const pal=PALETTES[S.pal];
 const pt=(r,c)=>{const d=r/45,hist=terrHist[((terrHead-(45-r))%46+46)%46];
   const x=(-1+2*c/159)*aspect*(0.55+0.75*d),y=-0.95+d*1.05+hist[c]*(0.35+0.95*d)*1.25;
   return[x,y,clamp(hist[c],0,1.2),d];};
 const seg=(a,b)=>{terrain.pos.set([a[0],a[1],0,b[0],b[1],0],n*6);
   const ca=[lerp(0.05,pal.dom[0],a[2]),lerp(0.1,pal.dom[1],a[2]),lerp(0.9,pal.dom[2],a[2])];
   const cb=[lerp(0.05,pal.acc[0],b[2]),lerp(0.1,pal.acc[1],b[2]),lerp(0.9,pal.acc[2],b[2])];
   const g=S.bright*1.5*gateF()*(0.25+a[3]);
   terrain.col.set([ca[0]*g,ca[1]*g,ca[2]*g,cb[0]*g,cb[1]*g,cb[2]*g],n*6);n++;};
 for(let r=0;r<46;r++)for(let c=0;c<159;c++)seg(pt(r,c),pt(r,c+1));
 for(let r=0;r<45;r+=2)for(let c=0;c<160;c+=4)seg(pt(r,c),pt(r+1,c));
 terrain.l.geometry.setDrawRange(0,n*2);
 terrain.l.geometry.attributes.position.needsUpdate=true;
 terrain.l.geometry.attributes.color.needsUpdate=true; }
function updateWire(now){ let n=0;const pal=PALETTES[S.pal];
 for(let r=0;r<42;r++){ const d=r/41; let prev=null;
  for(let c=0;c<200;c++){ const x01=c/199,x=(-1+2*x01)*aspect;
   const bi=Math.floor(x01*127);
   const y=-0.85+d*1.7+Math.sin(x01*9-now*2.2+r*0.35)*(0.05+0.16*A.bass)
     +A.bars[bi]*(0.35-0.2*d)*Math.sin(r*0.7+now);
   const p=[x,y]; if(prev){ wire.pos.set([prev[0],prev[1],0,p[0],p[1],0],n*6);
     const t=d,g=S.bright*1.1*gateF();
     const col=[lerp(0.1,pal.dom[0],t)*g,lerp(0.5,pal.dom[1],t)*g,lerp(1,pal.dom[2],t)*g];
     wire.col.set([...col,...col],n*6);n++; } prev=p; } }
 wire.l.geometry.setDrawRange(0,n*2);
 wire.l.geometry.attributes.position.needsUpdate=true;
 wire.l.geometry.attributes.color.needsUpdate=true; }

// ---------- GUI ----------
const modeSel=$('modeSel'),palSel=$('palSel'),barSel=$('barSel');
MODES.forEach((m,i)=>modeSel.add(new Option(m,i)));
PALETTES.forEach((p,i)=>palSel.add(new Option(p.name,i)));
BARCOLS.forEach((b,i)=>barSel.add(new Option(b,i)));
function syncGui(){ modeSel.value=S.mode;palSel.value=S.pal;barSel.value=S.barCol;
 $('bright').value=S.bright;$('aggro').value=S.aggro;$('sens').value=S.sens;
 $('brightV').textContent=S.bright.toFixed(2);$('aggroV').textContent=S.aggro.toFixed(2);
 $('sensV').textContent=S.sens.toFixed(2);$('volV').textContent=S.vol.toFixed(2);
 $('autoPat').checked=S.autoPat;$('autoPal').checked=S.autoPal;
 $('btnBlack').classList.toggle('active',S.black); }
modeSel.onchange=()=>setMode(+modeSel.value);
palSel.onchange=()=>{S.pal=+palSel.value;syncGui();};
barSel.onchange=()=>{S.barCol=+barSel.value;syncGui();};
$('bright').oninput=e=>{S.bright=+e.target.value;syncGui();};
$('aggro').oninput=e=>{S.aggro=+e.target.value;syncGui();};
$('sens').oninput=e=>{S.sens=+e.target.value;syncGui();};
$('vol').oninput=e=>{S.vol=+e.target.value;if(masterGain)masterGain.gain.value=S.vol;syncGui();};
$('autoPat').onchange=e=>S.autoPat=e.target.checked;
$('autoPal').onchange=e=>S.autoPal=e.target.checked;
$('inSel').onchange=e=>startInput(e.target.value).catch(err=>alert(err.message));
function setMode(m){ S.mode=((m%8)+8)%8; taa.reset();
 if(S.mode===7){orbColor=[...PALETTES[S.pal].dom];orbStart=performance.now()/1000;}
 syncGui(); }
$('btnFull').onclick=()=>document.fullscreenElement?document.exitFullscreen():document.documentElement.requestFullscreen();
$('btnDrop').onclick=()=>{A.explode=1;A.whiteFlash=0.95;A.preDrop=false;A.blackout=0;A.buildProg=0;setSection('DROP',5);};
$('btnPat').onclick=()=>switchPattern(true);
$('btnBlack').onclick=()=>{S.black=!S.black;syncGui();};
$('btnClub').onclick=()=>{S.bright=1.95;S.aggro=1.75;syncGui();};
for(const [id,kind] of [['startDemo','demo'],['startMic','mic'],['startScreen','screen'],['startFile','file']])
 $(id).onclick=()=>startInput(kind).catch(err=>alert(err.message));
addEventListener('keydown',e=>{ const k=e.key.toLowerCase();
 if(k==='v'||k==='tab'){e.preventDefault();setMode(S.mode+(e.shiftKey?-1:1));}
 else if(k==='c'){S.pal=(S.pal+1)%PALETTES.length;syncGui();}
 else if(k>='0'&&k<='5'){S.pal=+k;syncGui();}
 else if(k===' '){e.preventDefault();$('btnDrop').onclick();}
 else if(k==='n')switchPattern(true);
 else if(k==='t'){S.barCol=(S.barCol+1)%8;syncGui();}
 else if(k==='f')$('btnFull').onclick();
 else if(k==='g')$('gui').classList.toggle('hidden');
 else if(k==='b')$('btnBlack').onclick();
 else if(k==='l')$('btnClub').onclick();
 else if(k==='+'||k==='='){S.sens=clamp(S.sens*1.15,0.25,4);syncGui();}
 else if(k==='-'){S.sens=clamp(S.sens/1.15,0.25,4);syncGui();} });
addEventListener('dblclick',()=>$('gui').classList.remove('hidden'));
let idleT=0; addEventListener('mousemove',()=>{idleT=0;$('stage').classList.remove('hidecursor');});
syncGui();
if(params.has('shot')){document.body.classList.add('notrans');$('start').classList.add('gone');$('gui').classList.add('hidden');}

// ---------- main loop ----------
let last=performance.now()/1000,frames=0,fpsT=0,statusT=0,emaDt=1/60,dynT=0;
const whiteQuad=fsQuad(`precision highp float;varying vec2 vUv;uniform float uFlash;
void main(){gl_FragColor=vec4(vec3(uFlash),1.0);}`,
 {uTime:{value:0},uAspect:{value:1},uLoud:{value:0},uKick:{value:0},uBass:{value:0},
  uMid:{value:0},uHigh:{value:0},uGain:{value:1},uDom:{value:new THREE.Vector3()},
  uAcc:{value:new THREE.Vector3()},uFlash:{value:0}});
function frame(){ requestAnimationFrame(frame);
 const now=performance.now()/1000,dt=clamp(now-last,0.001,0.1);last=now;
 frames++;fpsT+=dt; if(fpsT>=1){S.fps=Math.round(frames/fpsT);frames=0;fpsT=0;}
 idleT+=dt; if(idleT>3&&document.fullscreenElement)$('stage').classList.add('hidecursor');
 analyze(dt,now);
 if(params.has('shot')){S.autoPal=false;A.whiteFlash=0;A.silence=1;A.blackout=0;A.preDrop=false;A.loud=Math.max(A.loud,0.85);A.kickPulse=Math.max(A.kickPulse,0.65);A.pulse=A.kickPulse;A.accent=Math.max(A.accent,0.4);A.intensity=Math.max(A.intensity,0.8);}
 const laser=S.mode===0||S.mode===2, bars=S.mode===1||S.mode===2;
 beams.visible=laser;sheets.visible=laser;barsMesh.visible=bars;hazeMesh.visible=laser;
 flashMesh.visible=S.mode===3;ribbonMesh.visible=S.mode===4;
 terrain.l.visible=S.mode===5;wire.l.visible=S.mode===6;orbMesh.visible=S.mode===7;
 if(laser){computeBeams(dt,now);setU(hazeMesh,now);hazeMesh.material.uniforms.uGain.value*=0.10;}
 if(bars)updateBars();
 if(S.mode===3)setU(flashMesh,now);
 if(S.mode===4)setU(ribbonMesh,now);
 if(S.mode===5)updateTerrain(now);
 if(S.mode===6)updateWire(now);
 if(S.mode===7){setU(orbMesh,now);
   const fade=clamp((now-orbStart)/3,0,1);
   orbMesh.material.uniforms.uDom.value.set(...orbColor);
   orbMesh.material.uniforms.uGain.value*=fade;}
 whiteQuad.material.uniforms.uFlash.value=(A.whiteFlash+0.07*A.hatPulse+0.04*A.accent)*gateF()*0.9;
 bloom.strength=params.has('nobloom')?0:(0.36+0.28*A.kickPulse+0.34*A.explode+0.12*A.hatPulse)*clamp(S.bright/1.55,0.5,1.6);
 renderer.toneMappingExposure=1.02+0.22*A.kickPulse+0.2*A.explode;
 // dynamic resolution: hold ~50+fps by scaling render resolution 0.6-1.0
 if(!params.has('shot')&&!params.has('noscale')&&now>3){dynT+=dt;
   if(dynT>2){dynT=0;const fps=1/Math.max(emaDt,1e-4);
     if(fps<42&&S.renderScale>0.6){S.renderScale=Math.max(0.6,S.renderScale-0.15);resize();}
     else if(fps>57&&S.renderScale<1){S.renderScale=Math.min(1,S.renderScale+0.1);resize();}}}
 emaDt=lerp(emaDt,dt,0.05);
 if(params.has('nobloom'))renderer.render(scene,camera);
 else composer.render(); // TAA resolve inside composer (no jitter: measured worse)
 statusT+=dt; if(statusT>0.25){statusT=0;
   $('status').textContent=`${MODES[S.mode]} | ${PATTERNS[S.pattern]} | ${A.section}${A.preDrop?' (暗転)':''} | ${Math.round(A.bpm)}BPM | ${A.genre} | ${S.fps}fps${S.renderScale<1?' x'+S.renderScale.toFixed(2):''}`;
   $('levelBar').style.width=`${clamp(A.loud*100,0,100)}%`; }
}
frame();
window.__projectclub={S,A,PATTERNS,switchPattern,setMode,taa,gateF,patHist,renderer,composer,scene,camera,frame,bloom};
if(params.get('demo')==='1')startInput('demo').then(()=>{if(params.has('shot'))$('gui').classList.add('hidden');}).catch(()=>{});
