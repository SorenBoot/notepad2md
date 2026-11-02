//=============================================================================
//
//  TextTools.h — 选区文本小工具（纯逻辑，不依赖 Scintilla / 界面）
//
//  约定：
//    - 输入一律是 UTF-16 缓冲区 + 显式长度（const WCHAR *s, int len），
//      不要求 '\0' 结尾；len <= 0 视为空输入。
//    - 产出文本的函数返回 malloc 的新缓冲区（'\0' 结尾），长度写入 *outLen
//      （outLen 可为 NULL），用 TT_Free() 释放。
//    - 返回 NULL 表示「没有可替换的结果」：空输入、结果与原文完全相同、
//      无法识别（时间戳）、API 不可用（简繁转换）或内存不足。
//      此时 *outLen 置 0。调用方遇到 NULL 一律不改文档即可。
//    - 码点按 UTF-16 代理对正确合并；孤立代理按单个字符处理。
//
//=============================================================================

#ifndef TEXTTOOLS_H
#define TEXTTOOLS_H

#include <windows.h>

void TT_Free(void *p);

/*---------------------------------------------------------------------------
  字数统计
---------------------------------------------------------------------------*/

typedef struct {
  int cjk;           /* 汉字、假名、谚文，每个算 1 */
  int words;         /* 拉丁/希腊/西里尔字母和数字组成的连续串，每串算 1；
                        串内的 ' ’ - _ 以及数字之间的 . , 不断词 */
  int wordsTotal;    /* cjk + words */
  int chars;         /* 码点数，不含 CR / LF（emoji 算 1） */
  int charsNoSpace;  /* 再去掉所有空白（含全角空格 U+3000） */
  int lines;         /* 非空文本 = 换行数 + 1；末尾的换行不再多算一行；
                        CRLF / CR / LF 都算一个换行；空文本为 0 */
} TT_COUNTS;

void TT_CountText(const WCHAR *s, int len, TT_COUNTS *pc);

/*---------------------------------------------------------------------------
  数字统计
    识别：[-]digits[,ddd...][.digits]
    - '-' 紧贴数字且前面不是字母/数字/'_' 才算负号（"5-3" 是 5 和 3）
    - 千分位只接受首段 1~3 位、后续每段恰好 3 位（"1,234,567"）；
      不合规的逗号当分隔符："1,23" 是 1 和 23 两个数
    - 前后紧贴字母/数字/'_' 的不算（"abc123"、"12px"、"0x1F"），
      "1.2.3" 这类点号连串整体跳过
    没有数字时 count == 0，其余字段为 0。
---------------------------------------------------------------------------*/

typedef struct {
  double count;
  double sum;
  double avg;
  double min;
  double max;
} TT_NUMSTATS;

void TT_NumberStats(const WCHAR *s, int len, TT_NUMSTATS *pn);

/*---------------------------------------------------------------------------
  命名风格转换
    逐个转换标识符串（ASCII 字母、数字、'_'、'-'），其它字符原样保留。
    分词：'_' / '-'、小写→大写、数字→大写、缩写边界
         （"HTTPServer" → http server；"getHTTPResponse2Code" →
           get http response2 code）。
    标识符首尾的 '_' / '-' 原样保留（"__init__" 不变）。
    无变化返回 NULL。
---------------------------------------------------------------------------*/

enum {
  TT_CASE_CAMEL = 0,  /* fooBarBaz */
  TT_CASE_PASCAL,     /* FooBarBaz */
  TT_CASE_SNAKE,      /* foo_bar_baz */
  TT_CASE_KEBAB,      /* foo-bar-baz */
  TT_CASE_CONSTANT    /* FOO_BAR_BAZ */
};

WCHAR *TT_ConvertNaming(const WCHAR *s, int len, int mode, int *outLen);

/*---------------------------------------------------------------------------
  时间戳
    biasMinutes：本地时间相对 UTC 的偏移，UTC+8 为 +480。
---------------------------------------------------------------------------*/

/* v 为秒（ms == FALSE）或毫秒（ms == TRUE）。
   输出 "yyyy-MM-dd HH:mm:ss"，ms 时加 ".fff"。年份超出 1..9999 返回 FALSE。 */
BOOL TT_EpochToText(long long v, BOOL ms, int biasMinutes, WCHAR out[64]);

/* 解析 "yyyy-MM-dd"、"yyyy/MM/dd"，可跟 [空格|T]HH:mm[:ss[.fff]]（毫秒丢弃）。
   首尾空白忽略。成功返回 TRUE，*outSeconds 为 UTC 纪元秒。 */
BOOL TT_TextToEpoch(const WCHAR *s, int len, int biasMinutes,
                    long long *outSeconds);

/* 去掉首尾空白后：恰好 10 位数字 = 秒、13 位 = 毫秒 → 本地时间文本；
   否则按日期文本解析 → 纪元秒字符串。
   使用系统当前时区（含夏令时）。无法识别返回 NULL。 */
WCHAR *TT_ConvertTimestamp(const WCHAR *s, int len, int *outLen);

/*---------------------------------------------------------------------------
  中英文之间加空格
    在 CJK 字符（汉字/假名/谚文，不含 CJK 标点和全角字符）与 ASCII 字母
    或数字之间插入一个空格，两个方向都加；已有空格不重复加（幂等）。
    同一行内的反引号代码 `...` 和 http:// / https:// 开头直到空白的 URL
    内部不动。无变化返回 NULL。
---------------------------------------------------------------------------*/

WCHAR *TT_CjkSpacing(const WCHAR *s, int len, int *outLen);

/*---------------------------------------------------------------------------
  标点统一（两个函数都跳过反引号代码和 URL）
    TT_PunctToChinese：, . ? ! : ; ( ) 在「同一行内前一个非空白字符是 CJK
      或刚转换出的中文标点」时转全角，并去掉紧跟的单个空格。
      ')' 跟随与之配对的 '(' 是否转换；"..." 连点、数字间小数点、
      紧贴 ASCII 字母数字的 '.'（"文件.txt"）不转。
    TT_PunctToEnglish：，。？！：；（）、“”‘’ → , . ? ! : ; ( ) , " " ' '，
      , . ? ! : ; 后面若紧跟非空白、非结尾、非收尾标点，补一个空格。
    无变化返回 NULL。
---------------------------------------------------------------------------*/

WCHAR *TT_PunctToChinese(const WCHAR *s, int len, int *outLen);
WCHAR *TT_PunctToEnglish(const WCHAR *s, int len, int *outLen);

/*---------------------------------------------------------------------------
  全角 / 半角
    TT_ToHalfWidth：U+FF01..FF5E → U+0021..007E，U+3000 → ' '
    TT_ToFullWidth：反向，只处理 0x21..0x7E 和空格；CR/LF/TAB 不动
    无变化返回 NULL。
---------------------------------------------------------------------------*/

WCHAR *TT_ToHalfWidth(const WCHAR *s, int len, int *outLen);
WCHAR *TT_ToFullWidth(const WCHAR *s, int len, int *outLen);

/*---------------------------------------------------------------------------
  简繁转换（LCMapStringEx，zh-CN）
    无变化或 API 失败返回 NULL。
---------------------------------------------------------------------------*/

WCHAR *TT_ChineseConvert(const WCHAR *s, int len, BOOL toTraditional,
                         int *outLen);

#endif /* TEXTTOOLS_H */
