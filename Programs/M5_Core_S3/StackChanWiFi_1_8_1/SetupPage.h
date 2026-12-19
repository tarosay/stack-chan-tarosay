#pragma once
// ページは全てフラッシュから送信。設定用 AP の外へのアクセスは不要。
static const char pageStart[] = R"HTML(<!doctype html>
<html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>スタックチャンの Wi-Fi 設定</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#edf4f4;color:#132f3d;font:16px/1.5 sans-serif}
main{max-width:490px;margin:0 auto;padding:22px 16px 28px}
header{display:flex;align-items:center;gap:11px;font-weight:750;letter-spacing:.11em;font-size:12px}
svg{width:46px}h1{font-size:25px;letter-spacing:.01em;margin:17px 0 4px}
p{font-size:14px;color:#445e69;margin:0 0 16px}
form{padding:17px;border-radius:18px;border:1px solid #d4e2e2;background:white}
label,.line{display:block;font-size:15px;font-weight:700}
.line{display:flex;justify-content:space-between;align-items:center;gap:6px;margin-bottom:8px}
input:not([type=checkbox]):not([type=radio]){display:block;width:100%;border:1px solid #93a9b0;padding:12px;color:#162e39;border-radius:9px;margin:7px 0;background:white;font:16px/1.45 sans-serif;min-height:49px}
input:focus-visible,button:focus-visible{outline:3px solid #39c6ba}
small{font-size:13px;color:#465c69;display:block;margin-bottom:12px}
button{border:0;color:white;background:#00695f;font:bold 16px sans-serif;width:100%;padding:14px 6px;border-radius:12px;cursor:pointer}
button:active{background:#06483f}.check{font-weight:500;margin:12px 0 18px;font-size:14px}
input[type=checkbox],input[type=radio]{vertical-align:middle;width:19px;height:19px;accent-color:#00695f;margin:0 5px 0 0;flex:none}
aside{background:#fff0d6;padding:10px;border-radius:8px;margin-bottom:14px}footer{font-size:13px;color:#536874;margin:14px 4px}b{color:#00594f}
#mode{background:#e5f5f1;color:#00675c;width:auto;font-size:14px;padding:9px 11px;border-radius:9px}
fieldset{border:1px solid #bdced1;border-radius:11px;padding:0;margin:0;min-width:0;max-height:216px;overflow:auto}
.net{display:flex;gap:6px;align-items:center;cursor:pointer;font-size:16px;font-weight:600;min-height:51px;padding:10px 11px}
.net+.net{border-top:1px solid #dee7e8}
.net:has(:checked){background:#def5ee;color:#005b50}
.net bdi{overflow-wrap:anywhere;white-space:pre-wrap}
.net i{flex:none;margin-left:auto;width:22px;height:17px;background:linear-gradient(currentColor,currentColor) left bottom/4px 6px no-repeat,linear-gradient(currentColor,currentColor) center bottom/4px 11px no-repeat,linear-gradient(currentColor,currentColor) right bottom/4px 16px no-repeat;color:#137a70}
.net i.s2{background-image:linear-gradient(currentColor,currentColor),linear-gradient(currentColor,currentColor),linear-gradient(#cddcde,#cddcde)}
.net i.s1{background-image:linear-gradient(currentColor,currentColor),linear-gradient(#cddcde,#cddcde),linear-gradient(#cddcde,#cddcde)}
#note{margin:8px 0 20px;overflow-wrap:anywhere} [hidden]{display:none!important}
</style>
<main><header><svg viewBox="0 0 60 44" aria-hidden="true"><rect width="60" height="44" rx="13" fill="#133040"/><g fill="#70ead6"><circle cx="15" cy="19" r="4"/><circle cx="45" cy="19" r="4"/></g><path fill="none" stroke="#fff" stroke-linecap="round" stroke-width="3" d="M24 25Q30 32 36 25"/></svg>STACK-CHAN　/　CORES3</header>
<h1>Wi-Fi 接続先の登録</h1>
<p><b>2.4 GHz</b> の Wi-Fi をタップしてください。</p>
<form method="post" action="/join" autocomplete="off" accept-charset="UTF-8">
<input type="hidden" name="token" value=")HTML";
static const char pageInputs[] = R"HTML(">
<div class="line"><span id="pick">接続先の SSID</span><button type="button" id="mode" hidden>手入力する</button></div>
<fieldset id="nets" aria-labelledby="pick">)HTML";
static const char pagePassword[] = R"HTML(</fieldset>
<div id="manual" hidden><input required disabled id="ssid" name="ssid" aria-labelledby="pick" autocorrect="off" autocapitalize="none" spellcheck="false" maxlength="32" placeholder="ネットワーク名を入力"></div>
<small id="note" aria-live="polite">設定開始時に見つかった Wi-Fi です。</small>
<label for="key">接続先のパスワード</label>
<input required id="key" name="key" type="password" autocomplete="new-password" minlength="8" maxlength="63" placeholder="8〜63 バイト">
<label class="check"><input id="show" type="checkbox"> パスワードを表示する</label>
<script>
(function(){
const byId=id=>document.getElementById(id);
const nets=byId('nets'),manual=byId('manual'),field=byId('ssid'),mode=byId('mode'),note=byId('note');
const count=nets.querySelectorAll('input').length;
function refresh(){
  const selected=nets.querySelector('input:checked');
  note.textContent=nets.disabled?(count?'SSID は最大32バイトです。':'候補がありません。SSID を入力してください。'):
   selected?'選択中　'+selected.value:'検出した '+count+' 件を電波の強い順に表示';
}
function switchTo(write){
  nets.disabled=nets.hidden=write;
  field.disabled=manual.hidden=!write;
  mode.textContent=write?'一覧から選ぶ':'手入力する';
  refresh();
}
mode.hidden=!count;
switchTo(!count);
mode.onclick=function(){switchTo(!nets.disabled);if(nets.disabled)field.focus()};
nets.onchange=refresh;
byId('show').onchange=function(){byId('key').type=this.checked?'text':'password'};
})();
</script>)HTML";
static const char pageFull[] = R"HTML(<aside>5件登録済みです。登録済みの SSID はそのまま更新できます。
<label class="check"><input type="checkbox" name="replace" value="yes"> 新規接続に成功したら、最後の接続が最も古い1件を入れ替える</label></aside>)HTML";
static const char pageEnd[] = R"HTML(<button type="submit">送信して CoreS3 を再起動</button></form>
<footer>送信後は設定用 Wi-Fi が切断されます。接続に成功した場合だけ本体に保存します。結果は本体の画面で確認してください。</footer></main></html>)HTML";
static const char pageDone[] = R"HTML(<!doctype html><html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>受付完了</title>
<main style="max-width:420px;margin:12vh auto;padding:24px;font:16px/1.8 sans-serif;color:#143c49"><h2>接続先を受け付けました</h2>CoreS3 が再起動し、接続を試します。本体に IP アドレスが表示されれば成功です。<p>設定画面が再び表示されたら、新しい QR コードで接続し直してください。</p></main></html>)HTML";
