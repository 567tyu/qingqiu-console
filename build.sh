#!/system/bin/sh
# ============================================================
#  青秋 · QingqiuConsole 编译脚本（必须带这些参数，ndk-build 才认这个工程）
#
#  为什么必须带：
#    本工程和 ImguiGL 模板一样只有 jni/ 目录，没有 AndroidManifest.xml，
#    ndk-build 默认要靠 manifest 找工程，所以必须显式指定：
#      NDK_PROJECT_PATH=.            工程根目录（当前目录）
#      APP_BUILD_SCRIPT=jni/Android.mk
#      NDK_APPLICATION_MK=jni/Application.mk
#    另外本工程：
#      - 必须 C++20（ANativeWindowCreator.h 用了 consteval / throw）
#      - 必须开异常（AIDE 默认会塞 -fno-exceptions，Android.mk 里用
#        LOCAL_CPPFLAGS += -fexceptions 盖回来）
#      - 必须链 zstd_static（AImGui 用 zstd 压帧）
#
#  用法：
#    sh build.sh           只编译 -> libs/arm64-v8a/qingqiu_console
#    sh build.sh run       编译 + 复制到 /data/local/tmp + root 运行
#    sh build.sh clean     清理 obj libs
#
#  环境变量：
#    NDK_PATH=/path/to/ndk     指定 NDK 目录（不设会自动找）
#    JOBS=8                    并行数
# ============================================================
set -u

ROOT=$(cd "$(dirname "$0")" && pwd)
cd "$ROOT" || exit 1
JOBS="${JOBS:-4}"
MODE="${1:-build}"

# ---- 找 NDK ----
find_ndk_build() {
  # 1) 环境变量
  if [ -n "${NDK_PATH:-}" ] && [ -x "$NDK_PATH/ndk-build" ]; then
    echo "$NDK_PATH/ndk-build"; return 0
  fi
  # 2) PATH 里
  if command -v ndk-build >/dev/null 2>&1; then
    command -v ndk-build; return 0
  fi
  # 3) 常见位置：AIDE / Android SDK / Termux
  for d in \
    /data/data/com.aide.ui/files/ndk/* \
    /data/data/com.aide.ui/no_backup/ndk/* \
    "$HOME"/android-sdk/ndk/* \
    "$HOME"/Android/Sdk/ndk/* \
    /sdcard/android-sdk/ndk/* \
    /storage/emulated/0/android-sdk/ndk/* \
    /data/local/tmp/ndk/* \
    /opt/android-ndk* ; do
    [ -x "$d/ndk-build" ] && { echo "$d/ndk-build"; return 0; }
  done
  return 1
}

if [ "$MODE" = "clean" ]; then
  rm -rf "$ROOT/obj" "$ROOT/libs"
  echo "[*] 已清理 obj/ libs/"
  exit 0
fi

NDK_BUILD=$(find_ndk_build) || {
  echo "[-] 找不到 ndk-build。请设置 NDK_PATH=/你的/ndk 目录 后重试。"
  exit 1
}
echo "[*] ndk-build: $NDK_BUILD"

# ---- 编译：这几个参数一个都不能少 ----
"$NDK_BUILD" \
  NDK_PROJECT_PATH="$ROOT" \
  APP_BUILD_SCRIPT="$ROOT/jni/Android.mk" \
  NDK_APPLICATION_MK="$ROOT/jni/Application.mk" \
  -j"$JOBS" || { echo "[-] 编译失败"; exit 2; }

OUT="$ROOT/libs/arm64-v8a/qingqiu_console"
[ -f "$OUT" ] || { echo "[-] 没有产物：$OUT"; exit 3; }
chmod 755 "$OUT"
echo "[+] 编译完成：$OUT"

if [ "$MODE" != "run" ]; then
  exit 0
fi

# ---- 运行：/storage 是 noexec，必须放 /data/local/tmp 再执行 ----
DIR="/data/local/tmp/qingqiu_ball"
BIN="/data/local/tmp/qingqiu_console"
echo "[*] 复制到 $BIN 并运行（仅 root）"
cp -f "$OUT" "$BIN" || { echo "[-] 复制失败，需要 root"; exit 4; }
chmod 755 "$BIN"
mkdir -p "$DIR" 2>/dev/null
rm -f "$DIR/stop.flag"
if [ "$(id -u)" = "0" ]; then
  exec "$BIN" "$DIR"
elif command -v su >/dev/null 2>&1; then
  exec su -c "'$BIN' '$DIR'"
else
  echo "[-] 需要 root"
  exit 4
fi
