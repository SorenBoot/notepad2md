#!/bin/sh
# 一条命令跑完全部自动化测试（rc 编码 / 词法器 / 格式化引擎 / 格式识别 /
# 日志接线 / 大日志 / 同词高亮 / 运行命令 / 格式化 E2E / 预览 /
# 文本与编解码命令 / 状态栏 / 编码识别 / Markdown / 加载安全 /
# 大文件着色 / 样式规范），共 22 个步骤
#
# 用法：
#   sh tests/run/run_all.sh               # 用 bin_new/notepad2md.exe
#   sh tests/run/run_all.sh bin/notepad2md.exe
#
set -u
cd "$(dirname "$0")/../.." || exit 1
EXE="${1:-bin_new/notepad2md.exe}"
if [ ! -f "$EXE" ]; then
  echo "找不到 $EXE，先构建：cd build && make OUTDIR=../bin_new"
  exit 1
fi

export PATH="/c/Tools/W64DEVKIT/w64devkit/w64devkit/bin:$PATH"
FAIL=0

# 第 0 步：.rc 分块编码（2 秒，纯静态检查，不依赖 exe）。
# 放最前面：编码写错会让所有界面文字变乱码，而编译照样通过。
echo "======== 0/22 rc 分块编码校验 ========"
python3 tests/run/check_rc_encoding.py || FAIL=1

echo "======== 1/22 词法器单元测试（不依赖 GUI） ========"
g++ -O1 -w -o /tmp/lexer_test tests/run/test_lexers.cxx scintilla/lexlib/WordList.cxx \
    -I tests/run/lexfake -I scintilla/include -I scintilla/lexlib || FAIL=1
/tmp/lexer_test || FAIL=1

echo "======== 2/22 日志词法器单元测试（不依赖 GUI） ========"
g++ -O1 -w -o /tmp/log_lexer_test tests/run/test_log.cxx scintilla/lexlib/WordList.cxx \
    -I tests/run/lexfake -I scintilla/include -I scintilla/lexlib || FAIL=1
/tmp/log_lexer_test || FAIL=1

echo "======== 3/22 格式化引擎单元测试（不依赖 GUI） ========"
gcc -O1 -Wall -Wextra -Wno-unused-parameter -std=c99 \
    -o /tmp/format_test tests/run/test_format.c \
    src/Format.c src/Format_Json.c src/Format_Xml.c src/Format_Sql.c src/Format_Ini.c \
    src/Format_Log.c \
    -Isrc || FAIL=1
/tmp/format_test || FAIL=1

echo "======== 3b/22 检查更新逻辑单元测试 ========"
gcc -O1 -Wall -Wextra -std=c99 -o /tmp/update_test tests/run/test_update.c     src/UpdateCheck.c -Isrc || FAIL=1
/tmp/update_test || FAIL=1

echo "======== 3c/22 文本工具 / 编解码 / 编码识别 / Markdown 工具 / 运行命令 单元测试 ========"
gcc -O1 -Wall -Wextra -Wno-unused-parameter -std=c99 -o /tmp/texttools_test tests/run/test_texttools.c src/TextTools.c -Isrc || FAIL=1
/tmp/texttools_test || FAIL=1
gcc -O1 -Wall -Wextra -Wno-unused-parameter -std=c99 -o /tmp/codectools_test tests/run/test_codectools.c src/CodecTools.c -Isrc -ladvapi32 || FAIL=1
/tmp/codectools_test || FAIL=1
gcc -O1 -Wall -Wextra -Wno-unused-parameter -std=c99 -o /tmp/encoding_test tests/run/test_encoding.c src/Encoding.c -Isrc || FAIL=1
/tmp/encoding_test || FAIL=1
gcc -O1 -Wall -Wextra -Wno-unused-parameter -std=c99 -o /tmp/mdtools_test tests/run/test_mdtools.c src/MdTools.c -Isrc || FAIL=1
/tmp/mdtools_test || FAIL=1
gcc -O1 -Wall -Wextra -Wno-unused-parameter -std=c99 -o /tmp/loadguard_test tests/run/test_loadguard.c src/LoadGuard.c -Isrc || FAIL=1
/tmp/loadguard_test || FAIL=1
gcc -DSTATIC_BUILD -DSCI_LEXER -D_UNICODE -DUNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
    -I scintilla/include -I src -I md4c -I res -O1 -w -o /tmp/runcmd_test \
    tests/run/test_runcmd.c src/RunCmd.c tests/run/stubs.c \
    -lshlwapi -lole32 -loleaut32 -luuid -lcomdlg32 || FAIL=1
/tmp/runcmd_test || FAIL=1

echo "======== 4/22 文件格式识别（GUI 探针） ========"
python3 tests/run/test_lexer_map.py --exe "$EXE" || FAIL=1

echo "======== 5/22 日志词法器接线（GUI 探针） ========"
python3 tests/run/test_log_lexer_map.py --exe "$EXE" || FAIL=1

echo "======== 6/22 检查更新 E2E（本地假 GitHub） ========"
python3 tests/run/test_update_e2e.py --exe "$EXE" || FAIL=1

echo "======== 7/22 大日志性能与稳定性 ========"
python3 tests/run/test_log_bigfile.py --exe "$EXE" --mb 20 || FAIL=1

echo "======== 8/22 同词高亮 E2E ========"
python3 tests/run/test_hilite_word.py --exe "$EXE" || FAIL=1

echo "======== 9/22 运行当前文件 E2E ========"
python3 tests/run/e2e_runcmd.py --exe "$EXE" || FAIL=1

echo "======== 10/22 格式化 / 压缩 / 校验 E2E ========"
python3 tests/run/e2e_format.py --exe "$EXE" || FAIL=1

echo "======== 11/22 预览回归 ========"
python3 tests/run/regress_preview.py --exe "$EXE" || FAIL=1

echo "======== 12/22 工具栏置顶按钮 E2E ========"
python3 tests/run/test_toolbar_pin.py --exe "$EXE" || FAIL=1

echo "======== 13/22 文本 / 编解码命令 E2E ========"
python3 tests/run/e2e_textcmd.py --exe "$EXE" || FAIL=1

echo "======== 14/22 状态栏 / 查找计数 / 不可见字符 E2E ========"
python3 tests/run/e2e_statusinfo.py --exe "$EXE" || FAIL=1

echo "======== 15/22 打开时编码识别 E2E ========"
python3 tests/run/e2e_encoding.py --exe "$EXE" || FAIL=1

echo "======== 16/22 Markdown 写作工具 E2E ========"
python3 tests/run/e2e_markdown.py --exe "$EXE" || FAIL=1

echo "======== 17/22 加载安全 E2E（超大文件 / 尾部字节 / 保存保护）========"
python3 tests/run/e2e_load_safety.py --exe "$EXE" || FAIL=1

echo "======== 18/22 大文件着色 E2E（可视区优先 / 打字延迟）========"
python3 tests/run/e2e_colourise.py --exe "$EXE" || FAIL=1

echo "======== 19/22 样式规范 E2E（语法无背景 / 交互高亮保留）========"
python3 tests/run/e2e_style_backgrounds.py --exe "$EXE" || FAIL=1

echo
if [ "$FAIL" -eq 0 ]; then
  echo "全部测试通过"
else
  echo "有用例失败，见上方输出"
fi
exit "$FAIL"
