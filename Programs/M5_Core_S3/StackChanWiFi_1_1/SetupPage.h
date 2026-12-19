#pragma once
// HTML はフラッシュに配置。最初の断片の直後にセッション値を追加する。
static const char pageStart[] = R"HTML(<!doctype html>
<html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>スタックチャンの Wi-Fi 設定</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#f2f5f5;color:#142c38;font:16px/1.6 system-ui,sans-serif}
main{max-width:480px;margin:0 auto;padding:26px 20px 34px}
header{display:flex;align-items:center;gap:12px;font-weight:750;letter-spacing:.09em;font-size:13px}
svg{width:50px}h1{font-size:26px;letter-spacing:.01em;margin:17px 0 6px}
p{font-size:14px;color:#425865;margin:0 0 18px}
form{padding:20px;border-radius:20px;border:1px solid #d6dfdf;background:white}
label{display:block;font-size:15px;font-weight:700}
input:not([type=checkbox]){display:block;width:100%;border:1px solid #9daeb3;padding:12px;color:#162e39;border-radius:9px;margin:6px 0;background:white;font:16px system-ui}
input:focus{outline:3px solid #39c6ba}
small{font-size:13px;color:#465c69;display:block;margin-bottom:16px}
button{border:0;color:white;background:#00695f;font:bold 16px system-ui;width:100%;padding:14px;border-radius:12px;cursor:pointer}
button:active{background:#06483f}.check{font-weight:500;margin:9px 0 16px;font-size:14px}input[type=checkbox]{vertical-align:middle;width:18px;height:18px;accent-color:#00695f}
aside{background:#fff0d6;padding:10px;border-radius:8px;margin-bottom:14px}footer{font-size:13px;color:#536874;margin:14px 4px}b{color:#00594f}
</style>
<main><header><svg viewBox="0 0 60 44" aria-hidden="true"><rect width="60" height="44" rx="13" fill="#133040"/><g fill="#70ead6"><circle cx="15" cy="19" r="4"/><circle cx="45" cy="19" r="4"/></g><path fill="none" stroke="#fff" stroke-linecap="round" stroke-width="3" d="M24 25Q30 32 36 25"/></svg>STACK-CHAN　/　CORES3</header>
<h1>Wi-Fi 接続先の登録</h1>
<p>スタックチャンが使う<b> 2.4 GHz </b>の接続先を入力してください。</p>
<form method="post" action="/join" autocomplete="off" accept-charset="UTF-8">
<input type="hidden" name="token" value=")HTML";
static const char pageInputs[] = R"HTML(">
<label for="ssid">接続先の SSID</label>
<input required id="ssid" name="ssid" list="networks" autocorrect="off" autocapitalize="none" spellcheck="false" maxlength="32" placeholder="ネットワーク名">
<datalist id="networks">)HTML";
static const char pagePassword[] = R"HTML(</datalist>
<small>候補にない場合は直接入力できます。最大32バイトです。</small>
<label for="key">接続先のパスワード</label>
<input required id="key" name="key" type="password" autocomplete="new-password" minlength="8" maxlength="63">
<small>8〜63バイト。CoreS3 の画面に出ている設定用のパスワードとは別です。</small>
<label class="check"><input id="show" type="checkbox"> パスワードを表示する</label>
<script>document.getElementById('show').onchange=function(){document.getElementById('key').type=this.checked?'text':'password'}</script>)HTML";
static const char pageFull[] = R"HTML(<aside>5件登録済みです。登録済みの SSID はそのまま更新できます。
<label class="check"><input type="checkbox" name="replace" value="yes"> 新規接続に成功したら、最後の接続が最も古い1件を入れ替える</label></aside>)HTML";
static const char pageEnd[] = R"HTML(<button>送信して CoreS3 を再起動</button></form>
<footer>送信すると設定用 Wi-Fi は切断されます。接続に成功した場合だけ本体に保存します。結果は本体の画面で確認してください。</footer></main></html>)HTML";
static const char pageDone[] = R"HTML(<!doctype html><html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>受付完了</title>
<main style="max-width:420px;margin:12vh auto;padding:24px;font:16px/1.8 system-ui;color:#143c49"><h2>接続先を受け付けました</h2>CoreS3 が再起動し、接続を試します。本体に IP アドレスが表示されれば成功です。<p>設定画面が再び表示されたら、新しい QR コードで接続し直してください。</p></main></html>)HTML";
