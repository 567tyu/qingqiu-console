#!/system/bin/sh
# ============================================================
#  青秋 · qingqiu_console 启动脚本
#  作用：/storage/emulated/0 是 noexec（不能直接执行里面的程序，
#        会报 can't execute: Permission denied），所以本脚本把
#        qingqiu_console 复制到 /data/local/tmp 再 chmod 755 运行。
#  用法： sh 启动-qingqiu_console.sh [qingqiu_console 所在路径]
#       不传路径时，默认在脚本同目录找 ./qingqiu_console
# ============================================================
set -u
SELF_DIR=$(dirname "$0")
SRC="${1:-$SELF_DIR/qingqiu_console}"
DIR="/data/local/tmp/qingqiu_ball"
BIN="/data/local/tmp/qingqiu_console"

if [ ! -f "$SRC" ]; then
  echo "[-] 找不到 qingqiu_console：$SRC"
  echo "    用法: sh $0 /storage/emulated/0/qingqiu_console"
  exit 1
fi

echo "[*] 复制到 $BIN（/storage 是 noexec，必须放 /data/local/tmp）"
cp -f "$SRC" "$BIN" || { echo "[-] 复制失败（没有写 /data/local/tmp 的权限，需要 root）"; exit 2; }
chmod 755 "$BIN" || exit 2
mkdir -p "$DIR" 2>/dev/null
rm -f "$DIR/stop.flag"

if [ "$(id -u)" = "0" ]; then
  exec "$BIN" "$DIR"
elif command -v su >/dev/null 2>&1; then
  echo "[*] 用 su 以 root 运行..."
  exec su -c "'$BIN' '$DIR'"
else
  echo "[-] 需要 root 运行"
  exit 4
fi
