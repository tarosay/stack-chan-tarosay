# スタックチャンの顔をスケッチ内で編集する

CoreS3 / CoreS3-SE 用。アバターの全ソースは `src/avatar/` にあります。
Arduino IDE で選択するボードは M5CoreS3 です。M5Unified と M5GFX は既存のインストールを使います。

## サンプルを試す

1. ZIP を展開して、`StackChanLocal` フォルダー内の `StackChanLocal.ino` を Arduino IDE で開きます。
2. まず「検証」でビルドします。実機に書き込むと現在のスケッチは置き換わります。
3. 書き込むと顔が表示され、まばたきや視線の移動が始まります。画面をタッチすると、通常 → 喜び → 怒り → 悲しみ → 眠気 → 通常の順に切り替わります。

サーボ、音声再生、Wi-Fi、MQTT は使いません。追加の配線は不要です。

## 既存のスケッチに組み込む

たとえば `MyRobot/MyRobot.ino` がある場合は、同梱の `src/avatar` を `MyRobot/src/avatar` にコピーします。
すでに `src` がある場合は、その中に `avatar` だけを追加します。同名のフォルダーがある場合は、先に差分を確認してください。
サンプルの .ino を既存のスケッチに混ぜると setup と loop が重複するので、必要な行だけ移します。

```cpp
#include <M5Unified.h>
#include "src/avatar/Avatar.h"

m5avatar::Avatar avatar;
```

- すでに `#include <Avatar.h>` があれば、上の相対パス指定に置き換えます。ほかの .cpp や .h からも、それぞれのファイル位置に合わせて参照します。
- `setup()` 内の `M5.begin(...)` の後で `avatar.init();` を一度だけ実行します。すでにある宣言や初期化は重複させません。
- `loop()` 内でタッチを使う場合は `M5.update();` を呼びます。顔の再描画は専用タスクが担当するため、`avatar.draw();` は不要です。
- 表情変更は初期化後に `avatar.setExpression(m5avatar::Expression::Happy);` で指定できます。口の開きは `avatar.setMouthOpenRatio(0.5f);` のように 0.0f（閉）から 1.0f（開）で指定します。
- アバターの .cpp は Arduino のビルド対象です。直接 #include する必要はありません。外部の M5Stack_Avatar の削除も不要です。
- `src` 配下は Arduino IDE のタブには表示されません。VS Code でスケッチのフォルダーを開いて編集できます。複製や配布にはフォルダー全体を使ってください。

## 顔のどこを変えるか

| src/avatar 内のファイル | 編集箇所 |
| --- | --- |
| Face.cpp | 冒頭の Face::Face() にある標準の顔の部品と位置。BoundingRect の引数は上からの距離、左からの距離の順（y, x） |
| Eye.cpp | 標準の目の描き方。大きさは Face.cpp の左右の new Eye(8, ...) の 8 が半径 |
| Mouth.cpp | 口の開きに応じた幅と高さ |
| Effect.h | ハート、怒りマーク、汗など |
| Avatar.cpp | 自動まばたき、視線移動、呼吸の周期 |
| faces/FaceTemplates.hpp | 別の顔のテンプレート。利用時は .ino から "src/avatar/faces/FaceTemplates.hpp" を追加 |

例として、Face.cpp で左右の `new Eye(8, ...)` の半径を両方 12 にすると、目が大きくなります。
変更はこのスケッチ内だけに反映されます。

## 取り込み元と変更点

[M5Stack_Avatar 0.10.0](https://github.com/stack-chan/m5stack-avatar/tree/7a90083edd9bbdc1a52ea13afe4d5c3b7fc7bfa8) の src 一式を利用しています。
著作権表示と MIT ライセンスは `src/avatar/LICENSE.txt` に収録しています。再配布時も残してください。

- DrawingUtils.hpp、Eyebrows.hpp、Eyes.hpp、Mouths.hpp、faces/FaceTemplates.hpp で、ライブラリ内ヘッダーの参照を相対パスに変更しました。
- Face.cpp で描画に使う Balloon、Effect、BatteryIcon の各オブジェクトをコンストラクタで生成するようにしました。元のコードではポインタが初期化されていませんでした。
- 元のオプション機能 `tasks/LipSync.h` は AquesTalkTTS を使います。サンプルでは読み込まないため、AquesTalkTTS のインストールは不要です。

[Arduino スケッチの仕様](https://docs.arduino.cc/arduino-cli/sketch-specification/) に従い、src 以下の再帰コンパイルを利用しています。

## ビルド確認

Arduino CLI 1.3.1、M5Stack 3.3.7（ESP-IDF v5.5.2-729-g87912cd291）、M5Unified 0.3.1、M5GFX 0.3.1 でコンパイルとリンクを確認しました。
ボードは M5CoreS3、パーティションは app3M_fat9M_16MB です。使用量は 580,083 / 3,145,728 バイトです。実機での表示とタッチは未確認です。
