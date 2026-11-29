#include "net/web_page.hpp"

// Die Spielseite fuer Gaeste ohne App. Die App liefert sie selbst aus (http://IP:Port/?g=Code);
// die Seite fragt alle 0,4 s den Stand ab und schickt Zuege. Regeln und Uhr kennt nur die App –
// die Seite zeigt nur, was die App erlaubt (Liste der legalen Zuege), deshalb klappen auch Plugin-Varianten.
// (In mehreren Stuecken, weil MSVC einzelne Zeichenketten-Literale auf 16 KB begrenzt.)

namespace chess::net {

static const char* const kPart1 = R"HTML(<!doctype html>
<html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<meta name="theme-color" content="#FBEFDC">
<title>ChessEngine</title>
<style>
:root{--bg:#F6E8D2;--paper:#FCF0DE;--ink:#1E1A16;--muted:#6E6355;--accent:#FF7A2F;--light:#EBDDC2;--dark:#7C9481;
--last:rgba(255,190,60,.55);--sel:rgba(255,122,47,.55);--red:#D9452B;--green:#3E8E5A}
@media (prefers-color-scheme:dark){:root{--bg:#1C1A17;--paper:#26231F;--ink:#F1E6D4;--muted:#A99C8A;--light:#C9BBA0;--dark:#5E7563}}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.4 ui-monospace,"Cascadia Mono","Roboto Mono",Menlo,monospace}
main{max-width:560px;margin:0 auto;padding:12px 16px 24px}
header{display:flex;align-items:center;gap:10px;padding:6px 0 12px;border-bottom:2px solid var(--ink);margin-bottom:12px}
header b{font:700 20px/1 Georgia,serif;letter-spacing:.5px}
header span{margin-left:auto;color:var(--muted);font-size:13px}
.bar{display:flex;align-items:center;gap:10px;height:44px}
.dot{width:22px;height:22px;border-radius:50%;border:2px solid var(--ink);flex:none}
.dot.w{background:#fff}.dot.b{background:#222}
.dot.turn{outline:3px solid var(--accent);outline-offset:2px}
.name{font-weight:700;overflow:hidden;white-space:nowrap;text-overflow:ellipsis}
.clock{margin-left:auto;min-width:96px;text-align:right;padding:6px 12px;font:700 22px/1 ui-monospace,monospace;
background:var(--paper);border:2px solid var(--ink);color:var(--muted)}
.clock.run{background:var(--ink);color:var(--bg)}.clock.low.run{background:var(--red);color:#fff}
#board{position:relative;display:grid;border:2px solid var(--ink);touch-action:manipulation;user-select:none;margin:6px 0}
.sq{position:relative;aspect-ratio:1;display:flex;align-items:center;justify-content:center}
.sq.l{background:var(--light)}.sq.d{background:var(--dark)}
.sq.last::before,.sq.sel::before{content:"";position:absolute;inset:0;background:var(--last)}
.sq.sel::before{background:var(--sel)}
.sq.chk::after{content:"";position:absolute;inset:6%;border-radius:50%;box-shadow:0 0 0 4px var(--red) inset}
.pc{position:relative;font-size:min(10vw,52px);line-height:1;pointer-events:none}
.pc.w{color:#fff;-webkit-text-stroke:1.4px #1E1A16;paint-order:stroke fill}
.pc.b{color:#1E1A16}
.pc.x{font:700 min(6vw,28px)/1 Georgia,serif;width:72%;aspect-ratio:1;border-radius:50%;display:flex;align-items:center;
justify-content:center;border:2px solid #1E1A16}
.pc.x.w{background:#fff;color:#1E1A16;-webkit-text-stroke:0}.pc.x.b{background:#1E1A16;color:#fff}
.sec{position:absolute;right:6%;top:6%;width:24%;height:24%;border-radius:50%;background:var(--accent);border:2px solid #1E1A16}
.hint{position:absolute;width:30%;height:30%;border-radius:50%;background:rgba(30,26,22,.28)}
.hint.cap{width:86%;height:86%;background:none;box-shadow:0 0 0 5px rgba(30,26,22,.28) inset}
.co{position:absolute;font-size:10px;font-weight:700;opacity:.7}.co.f{right:3px;bottom:1px}.co.r{left:3px;top:1px}
.sq.l .co{color:var(--dark)}.sq.d .co{color:var(--light)}
#status{min-height:48px;margin:10px 0;padding:12px 14px;border:2px solid var(--ink);background:var(--paper)}
#status.hi{background:#F9D74A;color:#1E1A16}
.row{display:flex;gap:10px;flex-wrap:wrap}
button{flex:1;min-height:48px;padding:10px 14px;border:2px solid var(--ink);background:var(--paper);color:var(--ink);
font:inherit;font-weight:700;cursor:pointer}
button.main{background:var(--accent);color:#1E1A16}
button:active{transform:translateY(1px)}
#moves{margin-top:14px;color:var(--muted);font-size:14px;word-spacing:2px}
#promo{position:fixed;inset:0;background:rgba(0,0,0,.45);display:none;align-items:center;justify-content:center;z-index:9}
#promo div{background:var(--paper);border:2px solid var(--ink);padding:14px;display:flex;gap:8px}
#promo button{font-size:40px;min-width:64px}
.hidden{display:none!important}
</style></head><body><main>
<header><b>&#9822; ChessEngine</b><span id="host"></span></header>
<div class="bar" id="topbar"><div class="dot" id="tdot"></div><div class="name" id="tname"></div><div class="clock" id="tclock"></div></div>
<div id="board"></div>
<div class="bar" id="botbar"><div class="dot" id="bdot"></div><div class="name" id="bname"></div><div class="clock" id="bclock"></div></div>
<div id="status">…</div>
<div class="row" id="actions">
<button id="bResign"></button><button id="bDraw"></button>
</div>
<div class="row hidden" id="drawAsk" style="margin-top:10px">
<button class="main" id="bDrawYes"></button><button id="bDrawNo"></button>
</div>
<div class="row hidden" id="pickRow" style="margin-top:10px"><button class="main" id="bPick"></button></div>
<div class="row hidden" id="again" style="margin-top:10px"><button class="main" id="bRematch"></button></div>
<div id="moves"></div>
</main>
<div id="promo"><div id="promoBox"></div></div>
)HTML";

static const char* const kPart2 = R"HTML(<script>
"use strict";
const DE=(navigator.language||"de").toLowerCase().startsWith("de");
const T=DE?{you:"Du",wait:"Warte auf den Gastgeber …",gone:"Diese Einladung ist nicht mehr offen. Bitte um einen neuen Link.",
lost:"Keine Verbindung zur App – seid ihr im selben WLAN?",watch:"Du schaust zu – der Platz ist schon vergeben.",
yourTurn:"Du bist am Zug.",theirTurn:" ist am Zug.",resign:"Aufgeben",draw:"Remis anbieten",drawSent:"Remis angeboten",
drawAsk:" bietet Remis an.",yes:"Annehmen",no:"Ablehnen",rematch:"Revanche anbieten",rematchSent:"Revanche angeboten …",
reallyResign:"Wirklich aufgeben?",won:"Du hast gewonnen!",lost2:"Du hast verloren.",drawn:"Remis.",white:"Weiß",black:"Schwarz",
check:" Schach!",start:"Die Partie beginnt.",
pick:"Geheime Auswahl: Tippe {n} deiner Bauern an. Sie werden zu geheimen Damen – sie sehen aus wie Bauern, ziehen aber wie eine Dame. ({k}/{n})",
pickDone:"Fertig",pickWait:"Warte, bis alle ihre geheimen Damen gewählt haben …"}
:{you:"You",wait:"Waiting for the host …",gone:"This invitation is no longer open. Ask for a new link.",
lost:"No connection to the app – are you on the same Wi-Fi?",watch:"You are watching – the seat is taken.",
yourTurn:"Your move.",theirTurn:" to move.",resign:"Resign",draw:"Offer draw",drawSent:"Draw offered",
drawAsk:" offers a draw.",yes:"Accept",no:"Decline",rematch:"Offer rematch",rematchSent:"Rematch offered …",
reallyResign:"Really resign?",won:"You won!",lost2:"You lost.",drawn:"Draw.",white:"White",black:"Black",
check:" Check!",start:"The game begins.",
pick:"Secret pick: tap {n} of your pawns. They become secret queens – they look like pawns but move like a queen. ({k}/{n})",
pickDone:"Done",pickWait:"Waiting until everyone has picked their secret queens …"};
const $=id=>document.getElementById(id);
const code=new URLSearchParams(location.search).get("g")||"";
const KEY="ce_"+code;
let token=localStorage.getItem(KEY)||"";
let S=null,sel=-1,failSince=0,pendingDraw=false,pendingRematch=false,stateAt=0,lastGid="",busy=false;
let pickSel=[],pickSent=false;
function picking(){return S&&S.pick&&S.pick.need&&me()&&!pickSent;}
$("bResign").textContent=T.resign;$("bDraw").textContent=T.draw;$("bDrawYes").textContent=T.yes;
$("bDrawNo").textContent=T.no;$("bRematch").textContent=T.rematch;$("bPick").textContent=T.pickDone;
function api(path,post){const sep=path.includes("?")?"&":"?";
 return fetch(path+sep+"t="+encodeURIComponent(token),{method:post?"POST":"GET",cache:"no-store"}).then(r=>r.json());}
async function join(){
 if(token)return;
 try{const r=await fetch("/api/join?g="+encodeURIComponent(code)+"&name="+encodeURIComponent(T.you),{cache:"no-store"});
  if(r.status===404){status(T.gone,true);return;}
  const j=await r.json();if(j.t){token=j.t;localStorage.setItem(KEY,token);}}catch(e){}
}
function status(text,hi){const s=$("status");s.textContent=text;s.classList.toggle("hi",!!hi);}
function fmt(ms){ms=Math.max(0,ms);const s=Math.floor(ms/1000),m=Math.floor(s/60),r=s%60;
 if(ms<10000)return m+":"+String(r).padStart(2,"0")+"."+Math.floor(ms%1000/100);
 if(m>=60)return Math.floor(m/60)+":"+String(m%60).padStart(2,"0")+":"+String(r).padStart(2,"0");
 return m+":"+String(r).padStart(2,"0");}
function me(){return S&&(S.you==="w"||S.you==="b")?S.you:"";}
function flipped(){return me()==="b";}
function legalFrom(sq){return S&&S.legal?S.legal.filter(m=>m[0]===sq):[];}
function myTurn(){return S&&!S.result&&me()&&S.turn===me();}
function render(){
 if(!S)return;
 const w=S.w,h=S.h,b=$("board");
 b.style.gridTemplateColumns="repeat("+w+",1fr)";
 const targets=new Map();if(sel>=0)for(const m of legalFrom(sel))targets.set(m[1],m);
 let html="";
 for(let row=0;row<h;row++)for(let col=0;col<w;col++){
  const file=flipped()?w-1-col:col,rank=flipped()?row:h-1-row,sq=rank*w+file;
  const p=S.b[sq]||"";let cls="sq "+((file+rank)%2?"l":"d");
  if(S.last&&(S.last[0]===sq||S.last[1]===sq))cls+=" last";
  if(sq===sel)cls+=" sel";if(sq===S.check)cls+=" chk";
  let inner="";
  if(p){const c=p[0],sym=p.slice(1),g=S.g&&S.g[sym];
   inner=g?'<span class="pc '+c+'">'+g+'︎</span>':'<span class="pc x '+c+'">'+sym+'</span>';}
  if(S.secret&&S.secret.includes(sq))inner+='<span class="sec"></span>';
  if(picking()&&pickSel.includes(sq))inner+='<span class="sec"></span>';
  if(targets.has(sq))inner+='<span class="hint'+(p?" cap":"")+'"></span>';
  if(row===h-1)inner+='<span class="co f">'+String.fromCharCode(97+file)+'</span>';
  if(col===0)inner+='<span class="co r">'+(rank+1)+'</span>';
  html+='<div class="'+cls+'" data-sq="'+sq+'">'+inner+'</div>';
 }
 b.innerHTML=html;
 const bottom=me()||"w",top=bottom==="w"?"b":"w";
 const nm=c=>S.names?S.names[c==="w"?0:1]:(c==="w"?T.white:T.black);
 $("tname").textContent=nm(top);$("bname").textContent=nm(bottom)+(me()?" ("+T.you+")":"");
 $("tdot").className="dot "+top+(S.turn===top&&!S.result?" turn":"");
 $("bdot").className="dot "+bottom+(S.turn===bottom&&!S.result?" turn":"");
 drawClocks();
 const over=!!S.result;
 $("actions").classList.toggle("hidden",!me()||over||!!S.pick);
 $("pickRow").classList.toggle("hidden",!picking());
 $("bPick").disabled=!S.pick||pickSel.length!==S.pick.count;
 $("again").classList.toggle("hidden",!me()||!over);
 $("bRematch").textContent=pendingRematch?T.rematchSent:T.rematch;
 const offerFromOther=S.draw&&S.draw!==me()&&me();
 $("drawAsk").classList.toggle("hidden",!offerFromOther||over);
 $("bDraw").textContent=S.draw===me()?T.drawSent:T.draw;
 if(S.pick&&me()){status(picking()?T.pick.replaceAll("{n}",S.pick.count).replace("{k}",pickSel.length):T.pickWait,picking());}
 else if(over){const r=S.result;let t=r==="1/2-1/2"?T.drawn:((r==="1-0")===(me()==="w")?T.won:T.lost2);
  if(!me())t=r;status(t+(S.reason?" "+S.reason:""),true);}
 else if(!me())status(T.watch);
 else if(offerFromOther)status(nm(S.draw)+T.drawAsk,true);
 else if(myTurn())status(T.yourTurn+(S.check>=0?T.check:""),true);
 else status(nm(S.turn)+T.theirTurn+(S.ply===0?" "+T.start:""));
 let mv="";if(S.san)S.san.forEach((s,i)=>{if(i%2===0)mv+=(i/2+1)+". ";mv+=s+" ";});
 $("moves").textContent=mv;
}
)HTML";

static const char* const kPart3 = R"HTML(function drawClocks(){
 if(!S||!S.clock){$("tclock").classList.add("hidden");$("bclock").classList.add("hidden");return;}
 const bottom=me()||"w",top=bottom==="w"?"b":"w";
 const live=c=>{let ms=S.clock[c==="w"?0:1];if(S.run===c&&!S.result)ms-=Date.now()-stateAt;return ms;};
 for(const [id,c] of [["tclock",top],["bclock",bottom]]){const el=$(id),ms=live(c);el.classList.remove("hidden");
  el.textContent=fmt(ms);el.classList.toggle("run",S.run===c&&!S.result);el.classList.toggle("low",ms<10000);}
}
function send(uci){if(busy)return;busy=true;sel=-1;
 api("/api/move?ply="+S.ply+"&m="+encodeURIComponent(uci),true).catch(()=>{}).finally(()=>{busy=false;poll();});
 // sofort zeigen: Figur zieht schon, Bestaetigung kommt mit dem naechsten Stand
 const m=S.legal.find(x=>x[2]===uci);if(m){S.b[m[1]]=S.b[m[0]];S.b[m[0]]="";S.last=[m[0],m[1]];S.legal=[];
  S.turn=S.turn==="w"?"b":"w";render();}
}
$("board").addEventListener("click",e=>{
 const pel=e.target.closest(".sq");
 if(pel&&picking()){const q=+pel.dataset.sq;const i=pickSel.indexOf(q);
  if(i>=0)pickSel.splice(i,1);else if(S.pick.cand.includes(q)&&pickSel.length<S.pick.count)pickSel.push(q);render();return;}
 const el=e.target.closest(".sq");if(!el||!myTurn())return;const sq=+el.dataset.sq;
 if(sel>=0){const opts=legalFrom(sel).filter(m=>m[1]===sq);
  if(opts.length===1){send(opts[0][2]);return;}
  if(opts.length>1){const box=$("promoBox");box.innerHTML="";
   for(const m of opts){const bt=document.createElement("button");const sym=m[3]||"?";
    bt.textContent=(S.g&&S.g[sym])?S.g[sym]+"︎":sym;bt.onclick=()=>{$("promo").style.display="none";send(m[2]);};box.appendChild(bt);}
   $("promo").style.display="flex";return;}
 }
 sel=legalFrom(sq).length?sq:-1;render();
});
$("promo").addEventListener("click",e=>{if(e.target.id==="promo")$("promo").style.display="none";});
$("bResign").onclick=()=>{if(confirm(T.reallyResign))api("/api/resign",true).then(poll,poll);};
$("bDraw").onclick=()=>{api("/api/draw?a=offer",true).then(poll,poll);};
$("bDrawYes").onclick=()=>{api("/api/draw?a=accept",true).then(poll,poll);};
$("bDrawNo").onclick=()=>{api("/api/draw?a=decline",true).then(poll,poll);};
$("bPick").onclick=()=>{if(!S||!S.pick||pickSel.length!==S.pick.count)return;pickSent=true;render();
 api("/api/pick?a="+pickSel.join(","),true).then(poll,poll);};
$("bRematch").onclick=()=>{pendingRematch=true;render();api("/api/rematch",true).then(poll,poll);};
let polling=false;
async function poll(){
 if(polling)return;polling=true;
 try{await join();
  const r=await fetch("/api/state?t="+encodeURIComponent(token),{cache:"no-store"});
  if(r.status===404){S=null;$("board").innerHTML="";status(T.gone,true);return;}
  const j=await r.json();failSince=0;
  if(j.waiting){status(T.wait);return;}
  if(j.gid!==lastGid){lastGid=j.gid;sel=-1;pendingRematch=false;pickSel=[];pickSent=false;}
  if(!busy){S=j;stateAt=Date.now();if(S.legal&&sel>=0&&!legalFrom(sel).length)sel=-1;render();}
  $("host").textContent=j.host||"";
 }catch(e){if(!failSince)failSince=Date.now();if(Date.now()-failSince>4000)status(T.lost,true);}
 finally{polling=false;}
}
setInterval(poll,400);setInterval(drawClocks,100);poll();
</script></body></html>
)HTML";

std::string guestWebPage() { return std::string(kPart1) + kPart2 + kPart3; }

}  // namespace chess::net
