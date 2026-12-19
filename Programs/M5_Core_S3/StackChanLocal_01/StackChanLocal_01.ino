// CoreS3 / CoreS3-SE 用。顔の描画にはこのスケッチ内のソースを使います。
#include <M5Unified.h>
#include "src/avatar/Avatar.h"

using m5avatar::Avatar;
using m5avatar::Expression;

Avatar avatar;
constexpr Expression expressions[] = {
  Expression::Neutral, Expression::Happy, Expression::Angry,
  Expression::Sad, Expression::Sleepy
};
constexpr size_t expressionCount = sizeof(expressions) / sizeof(expressions[0]);
size_t expressionIndex = 0;

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  avatar.init();  // 描画・まばたき・視線移動のタスクを起動。初期表情は Neutral。
}

void loop() {
  M5.update();
  if (M5.Touch.getDetail().wasPressed()) {
    // 指を置いた瞬間に一度だけ切り替える
    expressionIndex = (expressionIndex + 1) % expressionCount;
    avatar.setExpression(expressions[expressionIndex]);
  }
  delay(10);
}
