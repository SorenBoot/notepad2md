/* 单元测试：LoadGuard 的边界、溢出检查与尾部字节计算（P3：无产品上限） */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "LoadGuard.h"

static int g_fail = 0;
static int g_pass = 0;

static void check(const char *name, int ok, const char *detail)
{
  if (ok) {
    g_pass++;
    printf("  PASS %s\n", name);
  } else {
    g_fail++;
    printf("  FAIL %s  <- %s\n", name, detail ? detail : "");
  }
}

int main(void)
{
  WCHAR sz[32];
  ULONGLONG out;

  check("1 GiB - 1 仍是普通模式", !LG_NeedsPlainText(LG_PLAINTEXT_THRESHOLD - 1), "normal");
  check("正好 1 GiB 仍是普通模式", !LG_NeedsPlainText(LG_PLAINTEXT_THRESHOLD), "boundary");
  check("1 GiB + 1 进入纯文本模式", LG_NeedsPlainText(LG_PLAINTEXT_THRESHOLD + 1), "plain");
  check("2 GiB 进入纯文本模式", LG_NeedsPlainText(2ULL * 1024 * 1024 * 1024), "plain");
  check("0 字节不进入纯文本模式", !LG_NeedsPlainText(0), "empty");

  check("文档上限内允许", !LG_DocTooLarge(LG_EDITOR_MAX_DOC), "boundary");
  check("文档上限 + 1 拒绝", LG_DocTooLarge(LG_EDITOR_MAX_DOC + 1), "over");
  check("2 GiB 文档超限", LG_DocTooLarge(2ULL * 1024 * 1024 * 1024), "over");
  check("上限等于 INT_MAX - 1", LG_EDITOR_MAX_DOC == 2147483646ULL, "value");

  check("MulAdd 正常", LG_MulAdd(256, 4, 4, 4096, &out) && out == 1028, "256*4+4");
  check("MulAdd 零乘数", LG_MulAdd(0, 4, 4, 4096, &out) && out == 4, "0*4+4");
  check("MulAdd 恰好到限", LG_MulAdd(100, 4, 0, 400, &out) && out == 400, "boundary");
  check("MulAdd 超出限拒绝", !LG_MulAdd(101, 4, 0, 400, &out), "must fail");
  check("MulAdd 乘法溢出拒绝", !LG_MulAdd(1ULL << 40, 1ULL << 30, 0, ~0ULL, &out), "must fail");
  check("MulAdd limit 小于 extra", !LG_MulAdd(1, 1, 10, 5, &out), "must fail");

  check("UTF-16 13 字节 -> 尾部 1", LG_IncompleteTail(13, 2) == 1, "13 % 2");
  check("UTF-16 12 字节 -> 尾部 0", LG_IncompleteTail(12, 2) == 0, "12 % 2");
  check("UTF-32 18 字节 -> 尾部 2", LG_IncompleteTail(18, 4) == 2, "18 % 4");
  check("UTF-32 17 字节 -> 尾部 1", LG_IncompleteTail(17, 4) == 1, "17 % 4");
  check("UTF-32 16 字节 -> 尾部 0", LG_IncompleteTail(16, 4) == 0, "16 % 4");
  check("单位 0 安全", LG_IncompleteTail(13, 0) == 0, "must not divide by zero");

  LG_FormatSize(1048576, sz, 32);
  check("格式化 1 MiB", wcscmp(sz, L"1.0 MB") == 0, "got");
  LG_FormatSize(512 * 1024, sz, 32);
  check("格式化 512 KiB", wcscmp(sz, L"512 KB") == 0, "got");
  LG_FormatSize(LG_PLAINTEXT_THRESHOLD, sz, 32);
  check("格式化 1 GiB", wcscmp(sz, L"1.0 GB") == 0, "got");
  LG_FormatSize(1536ULL * 1024 * 1024, sz, 32);
  check("格式化 1.5 GiB", wcscmp(sz, L"1.5 GB") == 0, "got");

  printf("\nLoadGuard 单元测试: 通过 %d, 失败 %d\n", g_pass, g_fail);
  return g_fail == 0 ? 0 : 1;
}
