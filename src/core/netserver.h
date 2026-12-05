#ifndef netserver_h
#define netserver_h
#include "options.h"
#include "../AsyncWebServer/ESPAsyncWebServer.h"
#define APPEND_GROUP(name) strlcat(nsBuf, "\"" name "\",", sizeof(nsBuf))

enum requestType_e : uint8_t  { PLAYLIST=1, STATION=2, STATIONNAME=3, ITEM=4, TITLE=5, VOLUME=6, NRSSI=7, BITRATE=8, MODE=9, EQUALIZER=10, BALANCE=11, PLAYLISTSAVED=12, STARTUP=13, GETINDEX=14, GETACTIVE=15, GETSYSTEM=16, GETSCREEN=17, GETTIMEZONE=18, GETWEATHER=19, GETCONTROLS=20, DSPON=21, SDPOS=22, SDLEN=23, SDSNUFFLE=24, SDINIT=25, GETPLAYERMODE=26, CHANGEMODE=27, RECSTATUS=28 };
enum import_e      : uint8_t  { IMDONE=0, IMPL=1, IMWIFI=2 };
const char emptyfs_html[] PROGMEM = R"(
<!DOCTYPE html><html><head><meta name="viewport" content="width=device-width, initial-scale=1, minimum-scale=0.25"><meta charset="UTF-8">
<link rel="icon" type="image/png" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAEAAAABACAMAAACdt4HsAAAAYFBMVEUAAADYw1PcyVjYxFTaxlXYxFTbx1bcyVjZxVXbyFfcyFfaxlbax1bcyVjcyVjbyFfbyFfZxVXaxlbbx1fcyFjcyVjbx1fZxVXcyFjcyVjax1bbyFfcyVjbyFfax1bWwVKMlHGzAAAAH3RSTlMA+wv0zu6dBeVqSryjMRaCU97Fjz8liNk5HbFdDnWsEHoUsAAAAeFJREFUWMPtlllyrDAMRS1P2NjMQzc9RPvf5Ut1IPYjDRbJR1KVnD8Z7i1ZsgXsh1JW3usrC9Ta+2og620DiCjaaY65U4AIpqLqBb7R3B5xJucYRpI+U7jgHwsVLgjSLu74DmSvMTdhQVMMHAYeBhiQFAO5Y3CiGFzWBhDilmKQ4zsqm5uwQGvkCRfsytFkJIOhWWo+vz8uCfWMRqEVAJwsn+PsKgFA+YJR4UWe50Oc1Gt8vrFfyGC19153+afUvVMA+ADAaH5QXhvA/wB3yEICfgAqsvys8BngiPor4AaSpM8BN7lQRrrAbcBSLvMeKqmvVhtYh8mxqjCi7Tnnk4YDKYzRy9DPA2Uy9CoYDBShsCrKitxCnUUnm7qHFwyUYTlOAXYHWxP0TTzBbm1UBGIPfMkDZRcMur1bFPdAxEQPXhI1TNLSj+HxK9l9u8H41RrcKQZub5THbdxA7M3WAZL/EvRp0PDPGEgM9CxBqo9mYMcpAAPyzNZMx2aysUUWzYSi7lzSwALGGG3rvO/zurajM4BQJh0aXAGglACYg2v6uw64h2ZJfOIcp2lxh4ZgkEncRjAKF8AtYCI53M2mQc1IlNrAM7lyZ0akHKURsVaokxuLYxfD6ot8w+nOFuyP5/wDsZKME0E1GogAAAAASUVORK5CYII=">
<title>ёRadio - WEB Board Uploader</title><style>html, body { margin: 0; padding: 0; height: 100%; } body{background-color:#000;color:#e3d25f;font-size:20px;display:flex;flex-direction:column;}
hr{margin:20px 0;border:0; border-top:#555 1px solid;} p{text-align:center;margin-bottom:10px;} section{max-width:500px; text-align:center;margin:0 auto 30px auto;padding:20px;flex:1;}
.hidden{display:none;}a { color: var(--accent-color); text-decoration: none; font-weight: bold } a:hover { text-decoration: underline }
#copy { text-align: center; padding: 14px; font-size: 14px; }
input[type=file]{color:#ccc;} input[type=file]::file-selector-button, input[type=submit]{border:2px solid #e3d25f;color:#000;padding:6px 16px;border-radius:25px;background-color:#e3d25f;margin:0 6px;cursor:pointer;}
input[type=submit]{font-size:18px;text-transform:uppercase;padding:8px 26px;margin-top:10px;font-family:Times;} span{color:#ccc} .flex{display:flex;justify-content: space-around;margin-top:10px;}
input[type=text],input[type=password]{width:170px;background:#272727;color:#e3d25f;padding:6px 12px;font-size:20px;border:#2d2d2d 1px solid;margin:4px 0 0 4px;border-radius:4px;outline:none;}
@media screen and (max-width:480px) {section{zoom:0.7;-moz-transform:scale(0.7);}}
</style>
<script type="text/javascript" src="/variables.js"></script>
</head><body>
<section>
<h2>ёRadio - WEB Board Uploader</h2>
<hr />
<span>Select <u>ALL</u> files from <i>yoRadio/data/www/</i><br />and upload them using the form below</span>
<hr />
<form action="/webboard" method="post" enctype="multipart/form-data">
<p><label for="www">www:</label> <input type="file" name="www" id="www" multiple></p>
<hr />
<span>-= OPTIONAL =-<br />You can also upload <i>playlist.csv</i><br />and <i>wifi.csv files</i> from your backup</span>
<p><label for="data">wifi:</label><input type="file" name="data" id="data" multiple></p>
<hr />
<p><input type="submit" name="submit" value="Upload Files"></p>
</form>
<div style="padding:10px 0 0;" id="wupload">
<hr />
<form name="wifiform" method="post" enctype="multipart/form-data">
<span>-= OPTIONAL =-<br />If you can't connect from PC to 192.168.4.1 address<br />setup WiFi connection first</span>
<div class="flex"><div><label for="ssid">ssid:</label><input type="text" id="ssid" name="ssid" value="" maxlength="30" autocomplete="off"></div>
<div><label for="pass">pass:</label><input type="password" id="pass" name="pass" value="" maxlength="40" autocomplete="off"></div>
</div>
<p><input type="submit" name="submit" value="Save Credentials"></p>
</form>
</div>
</section>
<p><a href="/emergency">emergency firmware uploader</a></p>
<div id="copy">powered by <a target="_blank" href="https://github.com/e2002/yoradio/">ёRadio</a><span id="version"></span></div>
</body>
<script>
document.wifiform.action = `/${formAction}`;
if(playMode=='player') document.getElementById("wupload").classList.add("hidden");
document.getElementById("version").innerHTML=` | v${yoVersion}`;
</script>
</html>
)";
const char index_html[] PROGMEM = R"(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
  <meta name="theme-color" content="#e3d25f">
  <meta name="apple-mobile-web-app-capable" content="yes">
  <meta name="apple-mobile-web-app-status-bar-style" content="default">
  <link rel="icon" type="image/png" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAEAAAABACAMAAACdt4HsAAAAYFBMVEUAAADYw1PcyVjYxFTaxlXYxFTbx1bcyVjZxVXbyFfcyFfaxlbax1bcyVjcyVjbyFfbyFfZxVXaxlbbx1fcyFjcyVjbx1fZxVXcyFjcyVjax1bbyFfcyVjbyFfax1bWwVKMlHGzAAAAH3RSTlMA+wv0zu6dBeVqSryjMRaCU97Fjz8liNk5HbFdDnWsEHoUsAAAAeFJREFUWMPtlllyrDAMRS1P2NjMQzc9RPvf5Ut1IPYjDRbJR1KVnD8Z7i1ZsgXsh1JW3usrC9Ta+2og620DiCjaaY65U4AIpqLqBb7R3B5xJucYRpI+U7jgHwsVLgjSLu74DmSvMTdhQVMMHAYeBhiQFAO5Y3CiGFzWBhDilmKQ4zsqm5uwQGvkCRfsytFkJIOhWWo+vz8uCfWMRqEVAJwsn+PsKgFA+YJR4UWe50Oc1Gt8vrFfyGC19153+afUvVMA+ADAaH5QXhvA/wB3yEICfgAqsvys8BngiPor4AaSpM8BN7lQRrrAbcBSLvMeKqmvVhtYh8mxqjCi7Tnnk4YDKYzRy9DPA2Uy9CoYDBShsCrKitxCnUUnm7qHFwyUYTlOAXYHWxP0TTzBbm1UBGIPfMkDZRcMur1bFPdAxEQPXhI1TNLSj+HxK9l9u8H41RrcKQZub5THbdxA7M3WAZL/EvRp0PDPGEgM9CxBqo9mYMcpAAPyzNZMx2aysUUWzYSi7lzSwALGGG3rvO/zurajM4BQJh0aXAGglACYg2v6uw64h2ZJfOIcp2lxh4ZgkEncRjAKF8AtYCI53M2mQc1IlNrAM7lyZ0akHKURsVaokxuLYxfD6ot8w+nOFuyP5/wDsZKME0E1GogAAAAASUVORK5CYII=">
  <link rel="stylesheet" href="theme.css" type="text/css" />
  <link rel="stylesheet" href="style.css" type="text/css" />
  <script type="text/javascript" src="variables.js"></script>
  <script type="text/javascript" src="script.js"></script>
  <script type="text/javascript" src="dragpl.js"></script>
  </head>
<body>
<div id="content" class="hidden progmem">
</div><!--content-->
<div id="progress"><span id="loader"></span></div>
<div id="heap"></div>
<a href="/dlna.html" style="position:fixed;right:10px;bottom:10px;z-index:10000;padding:7px 12px;border-radius:18px;background:#333;color:#e3d25f;text-decoration:none;font:14px sans-serif;">DLNA browser</a>
</body>
</html>
)";
#ifdef USE_DLNA
const char dlna_html[] PROGMEM = R"DLNA(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>yoRadio - DLNA</title>
<script src="/variables.js"></script>
<style>
*{box-sizing:border-box}body{margin:0;padding:16px;background:#111;color:#eee;font:16px Arial,sans-serif}
main{max-width:760px;margin:auto}h2{margin:4px 0 14px;color:#e3d25f}
button{border:0;border-radius:6px;padding:9px 13px;margin:3px;background:#333;color:#eee;font-size:15px;cursor:pointer}
button:disabled{opacity:.35;cursor:default}.primary{background:#a18d22;color:#111;font-weight:bold}
#status{padding:10px 0;color:#e3d25f;min-height:38px}.panel{background:#1b1b1b;border:1px solid #333;border-radius:8px;padding:12px;margin:12px 0}
.entry{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:9px 4px;border-bottom:1px solid #333}
.entry:last-child{border-bottom:0}.entry .name{min-width:0;overflow-wrap:anywhere}.muted{color:#999;font-size:13px}
#servers button{display:block;width:100%;text-align:left;margin:6px 0}
#nav{display:flex;align-items:center;gap:6px;flex-wrap:wrap}
#pager{display:flex;justify-content:space-between;align-items:center;margin-top:10px}
a{color:#e3d25f;text-decoration:none}
</style>
</head>
<body>
<main>
<h2>DLNA media library</h2>
<div id="status">Connecting...</div>
<div class="panel">
  <div id="topbar">
    <button id="discover">Discover servers</button>
    <a href="/" style="float:right;padding:9px">Back to player</a>
  </div>
  <div id="servers"></div>
</div>
<div class="panel" id="browser" hidden>
  <div id="nav">
    <button id="back">Back</button>
    <span id="path">Root</span>
    <button class="primary" id="playFolder">Play this folder</button>
  </div>
  <div id="listing"></div>
  <div id="pager">
    <button id="previous">Previous</button>
    <span id="pageInfo" class="muted"></span>
    <button id="next">Next</button>
  </div>
</div>
</main>
<script>
(function(){
  const status=document.getElementById('status');
  const servers=document.getElementById('servers');
  const browser=document.getElementById('browser');
  const listing=document.getElementById('listing');
  const pathLabel=document.getElementById('path');
  const playFolder=document.getElementById('playFolder');
  const backButton=document.getElementById('back');
  const previous=document.getElementById('previous');
  const next=document.getElementById('next');
  const pageInfo=document.getElementById('pageInfo');
  let ws=null, nav=[{id:'0',title:'Root'}], currentStart=0, currentReturned=0, currentTotal=0;
  function setStatus(s){status.textContent=s;}
  function send(command,value){if(ws&&ws.readyState===1)ws.send(command+'='+value);}
  function connect(){
    const scheme=location.protocol==='https:'?'wss://':'ws://';
    ws=new WebSocket(scheme+location.host+'/ws');
    ws.onopen=function(){
      if(typeof playerMode!=='undefined' && playerMode==='modedlna'){
        setStatus('Connected. Searching for DLNA servers...');
        send('dlnadiscover','1');
      }else{
        setStatus('Switch the radio to DLNA mode, then discover servers.');
      }
    };
    ws.onclose=function(){setStatus('WebSocket disconnected. Reload this page to reconnect.');};
    ws.onerror=function(){setStatus('WebSocket connection error.');};
    ws.onmessage=function(event){
      let data;try{data=JSON.parse(event.data);}catch(e){return;}
      if(!data.dlna_event)return;
      if(data.dlna_event==='error'){setStatus(data.message||'DLNA error');return;}
      if(data.dlna_event==='servers'){
        servers.innerHTML='';
        if(!data.count){setStatus('No DLNA media servers found.');return;}
        setStatus('Found '+data.count+' server(s). Select one:');
        data.servers.forEach(function(server){
          const button=document.createElement('button');
          button.textContent=(server.server||'Media server')+' — '+server.location;
          button.onclick=function(){
            nav=[{id:'0',title:'Root'}];
            browser.hidden=true;
            setStatus('Connecting to '+(server.server||server.location)+'...');
            send('dlnaselect',String(server.index));
          };
          servers.appendChild(button);
        });
      }else if(data.dlna_event==='listing'){
        currentStart=data.startingIndex||0;
        currentReturned=data.numberReturned||0;
        currentTotal=data.totalMatches||0;
        browser.hidden=false;
        listing.innerHTML='';
        pathLabel.textContent=nav.map(x=>x.title).join(' / ');
        backButton.disabled=nav.length<=1;
        playFolder.disabled=nav[nav.length-1].id==='0';
        if(!data.entries.length){
          listing.textContent='This folder is empty.';
        }else{
          data.entries.forEach(function(entry){
            const row=document.createElement('div');row.className='entry';
            const name=document.createElement('div');name.className='name';
            name.textContent=(entry.container?'📁 ':'♫ ')+entry.title;
            row.appendChild(name);
            if(entry.container){
              const open=document.createElement('button');open.textContent='Open';
              open.onclick=function(){nav.push({id:entry.id,title:entry.title});send('dlnabrowse',entry.id);};
              row.appendChild(open);
            }else{
              const type=document.createElement('span');type.className='muted';type.textContent=entry.mime||'audio';
              row.appendChild(type);
            }
            listing.appendChild(row);
          });
        }
        pageInfo.textContent=(currentTotal?((currentStart+1)+'–'+(currentStart+currentReturned)+' of '+currentTotal):'No entries');
        previous.disabled=currentStart===0;
        next.disabled=currentStart+currentReturned>=currentTotal||currentReturned===0;
        setStatus('Library contents loaded.');
      }else if(data.dlna_event==='playlist'){
        setStatus('Playlist opened: '+data.tracks+' tracks. Playback started.');
      }
    };
  }
  document.getElementById('discover').onclick=function(){send('dlnadiscover','1');setStatus('Searching for DLNA servers...');};
  backButton.onclick=function(){
    if(nav.length<=1)return;
    nav.pop();
    const current=nav[nav.length-1];
    if(current.id==='0')send('dlnaroot','1');else send('dlnabrowse',current.id);
  };
  playFolder.onclick=function(){if(nav.length>1)send('dlnaopen',nav[nav.length-1].id);};
  previous.onclick=function(){
    const offset=Math.max(0,currentStart-50);
    const id=nav[nav.length-1].id;
    send('dlnapage',id+'|'+offset);
  };
  next.onclick=function(){
    const offset=currentStart+currentReturned;
    const id=nav[nav.length-1].id;
    send('dlnapage',id+'|'+offset);
  };
  connect();
})();
</script>
</body>
</html>
)DLNA";
#endif

const char emergency_form[] PROGMEM = R"(
<form method="POST" action="/update" enctype="multipart/form-data">
  <input type="hidden" name="updatetarget" value="fw" />
  <label for="uploadfile">upload firmware</label>
  <input type="file" id="uploadfile" accept=".bin,.hex" name="update" />
  <input type="submit" value="Update" />
</form>
)";
struct nsRequestParams_t
{
  requestType_e type;
  uint8_t clientId;
};

class NetServer {
  public:
    import_e importRequest;
    bool resumePlay;
    char nsBuf[BUFLEN * 2], nsBuf2[BUFLEN];
  public:
    NetServer() {};
    bool begin(bool quiet=false);
    void loop();
    void requestOnChange(requestType_e request, uint8_t clientId);
    void setRSSI(int val) { rssi = val; };
    int  getRSSI()        { return rssi; };
    void chunkedHtmlPage(const String& contentType, AsyncWebServerRequest *request, const char * path);
    void onWsMessage(void *arg, uint8_t *data, size_t len, uint8_t clientId);
    bool irRecordEnable;
#if IR_PIN!=255
    void irToWs(const char* protocol, uint64_t irvalue);
    void irValsToWs(); 
#endif
    void resetQueue();
  private:
    requestType_e request;
    QueueHandle_t nsQueue;
    char _wscmd[200], _wsval[200];
    char wsBuf[BUFLEN*2];
    int rssi;
    uint32_t playerBufMax;
    void getPlaylist(uint8_t clientId);
    bool importPlaylist();
    void processQueue();
    int _readPlaylistLine(File &file, char * line, size_t size);
};

extern NetServer netserver;
extern AsyncWebSocket websocket;

#endif
