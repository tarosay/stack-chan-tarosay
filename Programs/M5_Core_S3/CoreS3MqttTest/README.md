# CoreS3 / CoreS3-SE から Windows の Mosquitto を確認する

アバターとは別の試験用スケッチです。書き込むと、現在本体で動いているプログラムが置き換わります。戻すときは元のスケッチをもう一度書き込みます。PC のサービスやファイアウォールの変更はありません。

## 試験条件

- モバイルホットスポットは 2.4 GHz、SSID は yamamoto、ゲートウェイは 192.168.137.1。
- PC でテスト用ブローカーが 192.168.137.1 の TCP 1883 で待ち受けていること。閉じた試験用ネットワークでの匿名・平文 MQTT です。信頼できる端末だけ接続してください。
- Arduino IDE のボードは M5CoreS3。既存の M5Unified と M5GFX を使用。PubSubClient 2.8 を src/mqtt に同梱しています。

## テスト

1. すでに起動した Mosquitto と mosquitto_sub のウィンドウはそのままにします。受信側を閉じていたら下記の受信コマンドを実行します。
2. ZIP を展開して CoreS3MqttTest.ino を開き、検証してから書き込みます。
3. 液晶に Send WiFi password と表示されたら、シリアルモニター（115200 bps）にホットスポットのパスワードだけを半角で入力して送信します。引用符は不要です。PC上の入力欄や履歴に残る可能性があります。入力内容はスケッチのログ・MQTTには出力しません。試験用にRAMでのみ保持します。
4. 液晶に MQTT ROUND TRIP OK が出ると、CoreS3 が送信した試験メッセージをブローカー経由で受信できています。PC では stackchan/probe/… に続き stackchan/test Hello from CoreS3 が表示されます。
5. 下記の送信コマンドを別の PowerShell で実行します。PC の受信側に stackchan/ping ping と stackchan/pong pong が表示されれば往復成功です。画面タッチで再試験できます。

### 受信コマンド

```powershell
& "C:\Program Files\mosquitto\mosquitto_sub.exe" -h 192.168.137.1 -p 1883 -t "#" -v
```

### 送信コマンド

```powershell
& "C:\Program Files\mosquitto\mosquitto_pub.exe" -h 192.168.137.1 -p 1883 -t "stackchan/ping" -m "ping"
```

## 失敗した場合

| 液晶表示 | 確認箇所 |
| --- | --- |
| WiFi / DHCP failed | SSID、2.4 GHz、パスワード、IP アドレス取得。パスワードを再送信すると再試験します。 |
| Check hotspot IP | GW の表示を PC のホットスポット側 IPv4 アドレスと照合してください。 |
| TCP failed | 192.168.137.1:1883 の待ち受け、ブローカーのログ、Avast と Windows のファイアウォール履歴を確認してください。この表示だけで原因は断定できません。 |
| MQTT failed | TCP 接続後のエラー。番号とブローカーのログを確認してください。 |
| MQTT echo failed | 購読・配信が許可されているか、ログを確認してください。 |

本体からの接続と液晶表示は実機未確認です。同梱ライブラリは [PubSubClient v2.8](https://github.com/knolleary/pubsubclient/tree/v2.8) です。ライセンスは src/mqtt/LICENSE.txt にあります。
