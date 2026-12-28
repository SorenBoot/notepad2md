/******************************************************************************
*
*
* Notepad2
*
* Edit.c
*   Text File Editing Helper Stuff
*
* See Readme.txt for more information about this source code.
* Please send me your comments to this work.
*
* See License.txt for details about distribution and modification.
*
*                                              (c) Florian Balmer 1996-2011
*                                                  florian.balmer@gmail.com
*                                               http://www.flos-freeware.ch
*
*
******************************************************************************/
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include "scintilla.h"
#include "scilexer.h"
#include "notepad2.h"
#include "edit.h"
#include "styles.h"
#include "dialogs.h"
#include "helpers.h"
#include "resource.h"
#include "TextCmd.h"
#include "StatusInfo.h"
#include "Encoding.h"
#include "LoadGuard.h"


extern HWND  hwndMain;
extern HWND  hwndEdit;
extern HINSTANCE g_hInstance;
extern LPMALLOC  g_lpMalloc;
extern DWORD dwLastIOError;
extern HWND hDlgFindReplace;
extern UINT cpLastFind;
extern BOOL bReplaceInitialized;

static EDITFINDREPLACE efrSave;
static BOOL bSwitchedFindReplace = FALSE;
static int xFindReplaceDlgSave;
static int yFindReplaceDlgSave;
extern int xFindReplaceDlg;
extern int yFindReplaceDlg;

extern int iDefaultEncoding;
extern int iDefaultEOLMode;
extern int iLineEndings[3];
extern BOOL bFixLineEndings;
extern BOOL bAutoStripBlanks;
extern int  iLargeFileColouriseMB;   /* 0 = always style only the visible window */


// Default Codepage and Character Set
extern int iDefaultCodePage;
extern int iDefaultCharSet;
extern BOOL bSkipUnicodeDetection;
extern BOOL bLoadASCIIasUTF8;
extern int iSrcEncoding;
extern int iWeakSrcEncoding;


// Supported Encodings
WCHAR wchANSI[8] = L"";
WCHAR wchOEM [8] = L"";

NP2ENCODING mEncoding[] = {
  { NCP_DEFAULT|NCP_RECODE,                          0, "ansi,ansi,ascii,",                                       61000, L"" },
  { NCP_8BIT|NCP_RECODE,                             0, "oem,oem,",                                               61001, L"" },
  { NCP_UNICODE|NCP_UNICODE_BOM,                     0, "",                                                       61002, L"" },
  { NCP_UNICODE|NCP_UNICODE_REVERSE|NCP_UNICODE_BOM, 0, "",                                                       61003, L"" },
  { NCP_UNICODE|NCP_RECODE,                          0, "utf-16,utf16,unicode,",                                  61004, L"" },
  { NCP_UNICODE|NCP_UNICODE_REVERSE|NCP_RECODE,      0, "utf-16be,utf16be,unicodebe,",                            61005, L"" },
  { NCP_UTF8|NCP_RECODE,                             0, "utf-8,utf8,",                                            61006, L"" },
  { NCP_UTF8|NCP_UTF8_SIGN,                          0, "utf-8,utf8,",                                            61007, L"" },
  { NCP_8BIT|NCP_RECODE,                       CP_UTF7, "utf-7,utf7,",                                            61008, L"" },
  { NCP_8BIT|NCP_RECODE, 720,   "DOS-720,dos720,",                                                                61009, L"" },
  { NCP_8BIT|NCP_RECODE, 28596, "iso-8859-6,iso88596,arabic,csisolatinarabic,ecma114,isoir127,",                  61010, L"" },
  { NCP_8BIT|NCP_RECODE, 10004, "x-mac-arabic,xmacarabic,",                                                       61011, L"" },
  { NCP_8BIT|NCP_RECODE, 1256,  "windows-1256,windows1256,cp1256",                                                61012, L"" },
  { NCP_8BIT|NCP_RECODE, 775,   "ibm775,ibm775,cp500,",                                                           61013, L"" },
  { NCP_8BIT|NCP_RECODE, 28594, "iso-8859-4,iso88594,csisolatin4,isoir110,l4,latin4,",                            61014, L"" },
  { NCP_8BIT|NCP_RECODE, 1257,  "windows-1257,windows1257,",                                                      61015, L"" },
  { NCP_8BIT|NCP_RECODE, 852,   "ibm852,ibm852,cp852,",                                                           61016, L"" },
  { NCP_8BIT|NCP_RECODE, 28592, "iso-8859-2,iso88592,csisolatin2,isoir101,latin2,l2,",                            61017, L"" },
  { NCP_8BIT|NCP_RECODE, 10029, "x-mac-ce,xmacce,",                                                               61018, L"" },
  { NCP_8BIT|NCP_RECODE, 1250,  "windows-1250,windows1250,xcp1250,",                                              61019, L"" },
  { NCP_8BIT|NCP_RECODE, 936,   "gb2312,gb2312,chinese,cngb,csgb2312,csgb231280,gb231280,gbk,",                   61020, L"" },
  { NCP_8BIT|NCP_RECODE, 10008, "x-mac-chinesesimp,xmacchinesesimp,",                                             61021, L"" },
  { NCP_8BIT|NCP_RECODE, 950,   "big5,big5,cnbig5,csbig5,xxbig5,",                                                61022, L"" },
  { NCP_8BIT|NCP_RECODE, 10002, "x-mac-chinesetrad,xmacchinesetrad,",                                             61023, L"" },
  { NCP_8BIT|NCP_RECODE, 10082, "x-mac-croatian,xmaccroatian,",                                                   61024, L"" },
  { NCP_8BIT|NCP_RECODE, 866,   "cp866,cp866,ibm866,",                                                            61025, L"" },
  { NCP_8BIT|NCP_RECODE, 28595, "iso-8859-5,iso88595,csisolatin5,csisolatincyrillic,cyrillic,isoir144,",          61026, L"" },
  { NCP_8BIT|NCP_RECODE, 20866, "koi8-r,koi8r,cskoi8r,koi,koi8,",                                                 61027, L"" },
  { NCP_8BIT|NCP_RECODE, 21866, "koi8-u,koi8u,koi8ru,",                                                           61028, L"" },
  { NCP_8BIT|NCP_RECODE, 10007, "x-mac-cyrillic,xmaccyrillic,",                                                   61029, L"" },
  { NCP_8BIT|NCP_RECODE, 1251,  "windows-1251,windows1251,xcp1251,",                                              61030, L"" },
  { NCP_8BIT|NCP_RECODE, 28603, "iso-8859-13,iso885913,",                                                         61031, L"" },
  { NCP_8BIT|NCP_RECODE, 863,   "ibm863,ibm863,",                                                                 61032, L"" },
  { NCP_8BIT|NCP_RECODE, 737,   "ibm737,ibm737,",                                                                 61033, L"" },
  { NCP_8BIT|NCP_RECODE, 28597, "iso-8859-7,iso88597,csisolatingreek,ecma118,elot928,greek,greek8,isoir126,",     61034, L"" },
  { NCP_8BIT|NCP_RECODE, 10006, "x-mac-greek,xmacgreek,",                                                         61035, L"" },
  { NCP_8BIT|NCP_RECODE, 1253,  "windows-1253,windows1253,",                                                      61036, L"" },
  { NCP_8BIT|NCP_RECODE, 869,   "ibm869,ibm869,",                                                                 61037, L"" },
  { NCP_8BIT|NCP_RECODE, 862,   "DOS-862,dos862,",                                                                61038, L"" },
  { NCP_8BIT|NCP_RECODE, 38598, "iso-8859-8-i,iso88598i,logical,",                                                61039, L"" },
  { NCP_8BIT|NCP_RECODE, 28598, "iso-8859-8,iso88598,csisolatinhebrew,hebrew,isoir138,visual,",                   61040, L"" },
  { NCP_8BIT|NCP_RECODE, 10005, "x-mac-hebrew,xmachebrew,",                                                       61041, L"" },
  { NCP_8BIT|NCP_RECODE, 1255,  "windows-1255,windows1255,",                                                      61042, L"" },
  { NCP_8BIT|NCP_RECODE, 861,   "ibm861,ibm861,",                                                                 61043, L"" },
  { NCP_8BIT|NCP_RECODE, 10079, "x-mac-icelandic,xmacicelandic,",                                                 61044, L"" },
  { NCP_8BIT|NCP_RECODE, 10001, "x-mac-japanese,xmacjapanese,",                                                   61045, L"" },
  { NCP_8BIT|NCP_RECODE, 932,   "shift_jis,shiftjis,shiftjs,csshiftjis,cswindows31j,mskanji,xmscp932,xsjis,",     61046, L"" },
  { NCP_8BIT|NCP_RECODE, 10003, "x-mac-korean,xmackorean,",                                                       61047, L"" },
  { NCP_8BIT|NCP_RECODE, 949,   "windows-949,windows949,ksc56011987,csksc5601,euckr,isoir149,korean,ksc56011989", 61048, L"" },
  { NCP_8BIT|NCP_RECODE, 28593, "iso-8859-3,iso88593,latin3,isoir109,l3,",                                        61049, L"" },
  { NCP_8BIT|NCP_RECODE, 28605, "iso-8859-15,iso885915,latin9,l9,",                                               61050, L"" },
  { NCP_8BIT|NCP_RECODE, 865,   "ibm865,ibm865,",                                                                 61051, L"" },
  { NCP_8BIT|NCP_RECODE, 437,   "ibm437,ibm437,437,cp437,cspc8,codepage437,",                                     61052, L"" },
  { NCP_8BIT|NCP_RECODE, 858,   "ibm858,ibm858,ibm00858,",                                                        61053, L"" },
  { NCP_8BIT|NCP_RECODE, 860,   "ibm860,ibm860,",                                                                 61054, L"" },
  { NCP_8BIT|NCP_RECODE, 10010, "x-mac-romanian,xmacromanian,",                                                   61055, L"" },
  { NCP_8BIT|NCP_RECODE, 10021, "x-mac-thai,xmacthai,",                                                           61056, L"" },
  { NCP_8BIT|NCP_RECODE, 874,   "windows-874,windows874,dos874,iso885911,tis620,",                                61057, L"" },
  { NCP_8BIT|NCP_RECODE, 857,   "ibm857,ibm857,",                                                                 61058, L"" },
  { NCP_8BIT|NCP_RECODE, 28599, "iso-8859-9,iso88599,latin5,isoir148,l5,",                                        61059, L"" },
  { NCP_8BIT|NCP_RECODE, 10081, "x-mac-turkish,xmacturkish,",                                                     61060, L"" },
  { NCP_8BIT|NCP_RECODE, 1254,  "windows-1254,windows1254,",                                                      61061, L"" },
  { NCP_8BIT|NCP_RECODE, 10017, "x-mac-ukrainian,xmacukrainian,",                                                 61062, L"" },
  { NCP_8BIT|NCP_RECODE, 1258,  "windows-1258,windows-258,",                                                      61063, L"" },
  { NCP_8BIT|NCP_RECODE, 850,   "ibm850,ibm850,",                                                                 61064, L"" },
  { NCP_8BIT|NCP_RECODE, 28591, "iso-8859-1,iso88591,cp819,latin1,ibm819,isoir100,latin1,l1,",                    61065, L"" },
  { NCP_8BIT|NCP_RECODE, 10000, "macintosh,macintosh,",                                                           61066, L"" },
  { NCP_8BIT|NCP_RECODE, 1252,  "windows-1252,windows1252,cp367,cp819,ibm367,us,xansi,",                          61067, L"" },
  { NCP_8BIT|NCP_RECODE, 37,    "ebcdic-cp-us,ebcdiccpus,ebcdiccpca,ebcdiccpwt,ebcdiccpnl,ibm037,cp037,",         61068, L"" },
  { NCP_8BIT|NCP_RECODE, 500,   "x-ebcdic-international,xebcdicinternational,",                                   61069, L"" },
/*{ NCP_8BIT|NCP_RECODE, 870,   "CP870,cp870,ebcdiccproece,ebcdiccpyu,csibm870,ibm870,",                          00000, L"" }, // IBM EBCDIC (Multilingual Latin-2) */
  { NCP_8BIT|NCP_RECODE, 875,   "x-EBCDIC-GreekModern,xebcdicgreekmodern,",                                       61070, L"" },
  { NCP_8BIT|NCP_RECODE, 1026,  "CP1026,cp1026,csibm1026,ibm1026,",                                               61071, L"" },
/*{ NCP_8BIT|NCP_RECODE, 1047,  "IBM01047,ibm01047,",                                                             00000, L"" }, // IBM EBCDIC (Open System Latin-1)
  { NCP_8BIT|NCP_RECODE, 1140,  "x-ebcdic-cp-us-euro,xebcdiccpuseuro,",                                           00000, L"" }, // IBM EBCDIC (US-Canada-Euro)
  { NCP_8BIT|NCP_RECODE, 1141,  "x-ebcdic-germany-euro,xebcdicgermanyeuro,",                                      00000, L"" }, // IBM EBCDIC (Germany-Euro)
  { NCP_8BIT|NCP_RECODE, 1142,  "x-ebcdic-denmarknorway-euro,xebcdicdenmarknorwayeuro,",                          00000, L"" }, // IBM EBCDIC (Denmark-Norway-Euro)
  { NCP_8BIT|NCP_RECODE, 1143,  "x-ebcdic-finlandsweden-euro,xebcdicfinlandswedeneuro,",                          00000, L"" }, // IBM EBCDIC (Finland-Sweden-Euro)
  { NCP_8BIT|NCP_RECODE, 1144,  "x-ebcdic-italy-euro,xebcdicitalyeuro,",                                          00000, L"" }, // IBM EBCDIC (Italy-Euro)
  { NCP_8BIT|NCP_RECODE, 1145,  "x-ebcdic-spain-euro,xebcdicspaineuro,",                                          00000, L"" }, // IBM EBCDIC (Spain-Latin America-Euro)
  { NCP_8BIT|NCP_RECODE, 1146,  "x-ebcdic-uk-euro,xebcdicukeuro,",                                                00000, L"" }, // IBM EBCDIC (UK-Euro)
  { NCP_8BIT|NCP_RECODE, 1147,  "x-ebcdic-france-euro,xebcdicfranceeuro,",                                        00000, L"" }, // IBM EBCDIC (France-Euro)
  { NCP_8BIT|NCP_RECODE, 1148,  "x-ebcdic-international-euro,xebcdicinternationaleuro,",                          00000, L"" }, // IBM EBCDIC (International-Euro)
  { NCP_8BIT|NCP_RECODE, 1149,  "x-ebcdic-icelandic-euro,xebcdicicelandiceuro,",                                  00000, L"" }, // IBM EBCDIC (Icelandic-Euro)
  { NCP_8BIT|NCP_RECODE, 20273, "x-EBCDIC-Germany,xebcdicgermany,",                                               00000, L"" }, // IBM EBCDIC (Germany)
  { NCP_8BIT|NCP_RECODE, 20277, "x-EBCDIC-DenmarkNorway,xebcdicdenmarknorway,ebcdiccpdk,ebcdiccpno,",             00000, L"" }, // IBM EBCDIC (Denmark-Norway)
  { NCP_8BIT|NCP_RECODE, 20278, "x-EBCDIC-FinlandSweden,xebcdicfinlandsweden,ebcdicpfi,ebcdiccpse,",              00000, L"" }, // IBM EBCDIC (Finland-Sweden)
  { NCP_8BIT|NCP_RECODE, 20280, "x-EBCDIC-Italy,xebcdicitaly,",                                                   00000, L"" }, // IBM EBCDIC (Italy)
  { NCP_8BIT|NCP_RECODE, 20284, "x-EBCDIC-Spain,xebcdicspain,ebcdiccpes,",                                        00000, L"" }, // IBM EBCDIC (Spain-Latin America)
  { NCP_8BIT|NCP_RECODE, 20285, "x-EBCDIC-UK,xebcdicuk,ebcdiccpgb,",                                              00000, L"" }, // IBM EBCDIC (UK)
  { NCP_8BIT|NCP_RECODE, 20290, "x-EBCDIC-JapaneseKatakana,xebcdicjapanesekatakana,",                             00000, L"" }, // IBM EBCDIC (Japanese Katakana)
  { NCP_8BIT|NCP_RECODE, 20297, "x-EBCDIC-France,xebcdicfrance,ebcdiccpfr,",                                      00000, L"" }, // IBM EBCDIC (France)
  { NCP_8BIT|NCP_RECODE, 20420, "x-EBCDIC-Arabic,xebcdicarabic,ebcdiccpar1,",                                     00000, L"" }, // IBM EBCDIC (Arabic)
  { NCP_8BIT|NCP_RECODE, 20423, "x-EBCDIC-Greek,xebcdicgreek,ebcdiccpgr,",                                        00000, L"" }, // IBM EBCDIC (Greek)
  { NCP_8BIT|NCP_RECODE, 20424, "x-EBCDIC-Hebrew,xebcdichebrew,ebcdiccphe,",                                      00000, L"" }, // IBM EBCDIC (Hebrew)
  { NCP_8BIT|NCP_RECODE, 20833, "x-EBCDIC-KoreanExtended,xebcdickoreanextended,",                                 00000, L"" }, // IBM EBCDIC (Korean Extended)
  { NCP_8BIT|NCP_RECODE, 20838, "x-EBCDIC-Thai,xebcdicthai,ibmthai,csibmthai,",                                   00000, L"" }, // IBM EBCDIC (Thai)
  { NCP_8BIT|NCP_RECODE, 20871, "x-EBCDIC-Icelandic,xebcdicicelandic,ebcdiccpis,",                                00000, L"" }, // IBM EBCDIC (Icelandic)
  { NCP_8BIT|NCP_RECODE, 20880, "x-EBCDIC-CyrillicRussian,xebcdiccyrillicrussian,ebcdiccyrillic,",                00000, L"" }, // IBM EBCDIC (Cyrillic Russian)
  { NCP_8BIT|NCP_RECODE, 20905, "x-EBCDIC-Turkish,xebcdicturkish,ebcdiccptr,",                                    00000, L"" }, // IBM EBCDIC (Turkish)
  { NCP_8BIT|NCP_RECODE, 20924, "IBM00924,ibm00924,ebcdiclatin9euro,",                                            00000, L"" }, // IBM EBCDIC (Open System-Euro Latin-1)
  { NCP_8BIT|NCP_RECODE, 21025, "x-EBCDIC-CyrillicSerbianBulgarian,xebcdiccyrillicserbianbulgarian,",             00000, L"" }, // IBM EBCDIC (Cyrillic Serbian-Bulgarian)
  { NCP_8BIT|NCP_RECODE, 50930, "x-EBCDIC-JapaneseAndKana,xebcdicjapaneseandkana,",                               00000, L"" }, // IBM EBCDIC (Japanese and Japanese Katakana)
  { NCP_8BIT|NCP_RECODE, 50931, "x-EBCDIC-JapaneseAndUSCanada,xebcdicjapaneseanduscanada,",                       00000, L"" }, // IBM EBCDIC (Japanese and US-Canada)
  { NCP_8BIT|NCP_RECODE, 50933, "x-EBCDIC-KoreanAndKoreanExtended,xebcdickoreanandkoreanextended,",               00000, L"" }, // IBM EBCDIC (Korean and Korean Extended)
  { NCP_8BIT|NCP_RECODE, 50935, "x-EBCDIC-SimplifiedChinese,xebcdicsimplifiedchinese,",                           00000, L"" }, // IBM EBCDIC (Chinese Simplified)
  { NCP_8BIT|NCP_RECODE, 50937, "x-EBCDIC-TraditionalChinese,xebcdictraditionalchinese,",                         00000, L"" }, // IBM EBCDIC (Chinese Traditional)
  { NCP_8BIT|NCP_RECODE, 50939, "x-EBCDIC-JapaneseAndJapaneseLatin,xebcdicjapaneseandjapaneselatin,",             00000, L"" }, // IBM EBCDIC (Japanese and Japanese-Latin)
  { NCP_8BIT|NCP_RECODE, 20105, "x-IA5,xia5,",                                                                    00000, L"" }, // Western European (IA5)
  { NCP_8BIT|NCP_RECODE, 20106, "x-IA5-German,xia5german,",                                                       00000, L"" }, // German (IA5)
  { NCP_8BIT|NCP_RECODE, 20107, "x-IA5-Swedish,xia5swedish,",                                                     00000, L"" }, // Swedish (IA5)
  { NCP_8BIT|NCP_RECODE, 20108, "x-IA5-Norwegian,xia5norwegian,",                                                 00000, L"" }, // Norwegian (IA5)
  { NCP_8BIT|NCP_RECODE, 20936, "x-cp20936,xcp20936,",                                                            00000, L"" }, // Chinese Simplified (GB2312)
  { NCP_8BIT|NCP_RECODE, 52936, "hz-gb-2312,hzgb2312,hz,",                                                        00000, L"" }, // Chinese Simplified (HZ-GB2312) */
  { NCP_8BIT|NCP_RECODE, 54936, "gb18030,gb18030,",                                                               61072, L"" },
  { NCP_UTF32|NCP_UTF32_BOM,                         12000, "",                                                   61073, L"" },
  { NCP_UTF32|NCP_UTF32_BE|NCP_UTF32_BOM,            12001, "",                                                   61074, L"" },
  { NCP_UTF32|NCP_RECODE,                            12000, "utf-32,utf32,utf-32le,utf32le,",                     61075, L"" },
  { NCP_UTF32|NCP_UTF32_BE|NCP_RECODE,               12001, "utf-32be,utf32be,",                                  61076, L"" },
/*{ NCP_8BIT|NCP_RECODE, 1361,  "johab,johab,",                                                                   00000, L"" }, // Korean (Johab)
  { NCP_8BIT|NCP_RECODE, 20932, "euc-jp,,",                                                                       00000, L"" }, // Japanese (JIS X 0208-1990 & 0212-1990)
  { NCP_8BIT|NCP_RECODE, 50220, "iso-2022-jp,iso2022jp,",                                                         00000, L"" }, // Japanese (JIS)
  { NCP_8BIT|NCP_RECODE, 50221, "csISO2022JP,csiso2022jp,",                                                       00000, L"" }, // Japanese (JIS-Allow 1 byte Kana)
  { NCP_8BIT|NCP_RECODE, 50222, "_iso-2022-jp$SIO,iso2022jpSIO,",                                                 00000, L"" }, // Japanese (JIS-Allow 1 byte Kana - SO/SI)
  { NCP_8BIT|NCP_RECODE, 50225, "iso-2022-kr,iso2022kr,csiso2022kr,",                                             00000, L"" }, // Korean (ISO-2022-KR)
  { NCP_8BIT|NCP_RECODE, 50227, "x-cp50227,xcp50227,",                                                            00000, L"" }, // Chinese Simplified (ISO-2022)
  { NCP_8BIT|NCP_RECODE, 50229, "iso-2022-cn,iso2022cn,",                                                         00000, L"" }, // Chinese Traditional (ISO-2022)
  { NCP_8BIT|NCP_RECODE, 20000, "x-Chinese-CNS,xchinesecns,",                                                     00000, L"" }, // Chinese Traditional (CNS)
  { NCP_8BIT|NCP_RECODE, 20002, "x-Chinese-Eten,xchineseeten,",                                                   00000, L"" }, // Chinese Traditional (Eten)
  { NCP_8BIT|NCP_RECODE, 51932, "euc-jp,eucjp,xeuc,xeucjp,",                                                      00000, L"" }, // Japanese (EUC)
  { NCP_8BIT|NCP_RECODE, 51936, "euc-cn,euccn,xeuccn,",                                                           00000, L"" }, // Chinese Simplified (EUC)
  { NCP_8BIT|NCP_RECODE, 51949, "euc-kr,euckr,cseuckr,",                                                          00000, L"" }, // Korean (EUC)
  { NCP_8BIT|NCP_RECODE, 57002, "x-iscii-de,xisciide,",                                                           00000, L"" }, // ISCII Devanagari
  { NCP_8BIT|NCP_RECODE, 57003, "x-iscii-be,xisciibe,",                                                           00000, L"" }, // ISCII Bengali
  { NCP_8BIT|NCP_RECODE, 57004, "x-iscii-ta,xisciita,",                                                           00000, L"" }, // ISCII Tamil
  { NCP_8BIT|NCP_RECODE, 57005, "x-iscii-te,xisciite,",                                                           00000, L"" }, // ISCII Telugu
  { NCP_8BIT|NCP_RECODE, 57006, "x-iscii-as,xisciias,",                                                           00000, L"" }, // ISCII Assamese
  { NCP_8BIT|NCP_RECODE, 57007, "x-iscii-or,xisciior,",                                                           00000, L"" }, // ISCII Oriya
  { NCP_8BIT|NCP_RECODE, 57008, "x-iscii-ka,xisciika,",                                                           00000, L"" }, // ISCII Kannada
  { NCP_8BIT|NCP_RECODE, 57009, "x-iscii-ma,xisciima,",                                                           00000, L"" }, // ISCII Malayalam
  { NCP_8BIT|NCP_RECODE, 57010, "x-iscii-gu,xisciigu,",                                                           00000, L"" }, // ISCII Gujarathi
  { NCP_8BIT|NCP_RECODE, 57011, "x-iscii-pa,xisciipa,",                                                           00000, L"" }, // ISCII Panjabi */
};


extern LPMRULIST mruFind;
extern LPMRULIST mruReplace;


//=============================================================================
//
//  EditCreate()
//
HWND EditCreate(HWND hwndParent)
{

  HWND hwnd;

  hwnd = CreateWindowEx(
           WS_EX_CLIENTEDGE,
           L"Scintilla",
           NULL,
           WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
           0,0,0,0,
           hwndParent,
           (HMENU)IDC_EDIT,
           g_hInstance,
           NULL);

  SendMessage(hwnd,SCI_SETCODEPAGE,iDefaultCodePage,0);
  SendMessage(hwnd,SCI_SETEOLMODE,SC_EOL_CRLF,0);
  SendMessage(hwnd,SCI_SETPASTECONVERTENDINGS,1,0);
  SendMessage(hwnd,SCI_SETMODEVENTMASK,/*SC_MODEVENTMASKALL*/SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT,0);
  SendMessage(hwnd,SCI_USEPOPUP,FALSE,0);
  SendMessage(hwnd,SCI_SETSCROLLWIDTH,2048,0);
  SendMessage(hwnd,SCI_SETSCROLLWIDTHTRACKING,TRUE,0);
  SendMessage(hwnd,SCI_SETENDATLASTLINE,TRUE,0);
  SendMessage(hwnd,SCI_SETCARETSTICKY,FALSE,0);
  SendMessage(hwnd,SCI_SETXCARETPOLICY,CARET_SLOP|CARET_EVEN,50);
  SendMessage(hwnd,SCI_SETYCARETPOLICY,CARET_EVEN,0);
  SendMessage(hwnd,SCI_SETMULTIPLESELECTION,FALSE,0);
  SendMessage(hwnd,SCI_SETADDITIONALSELECTIONTYPING,FALSE,0);
  SendMessage(hwnd,SCI_SETVIRTUALSPACEOPTIONS,SCVS_NONE,0);
  SendMessage(hwnd,SCI_SETADDITIONALCARETSBLINK,FALSE,0);
  SendMessage(hwnd,SCI_SETADDITIONALCARETSVISIBLE,FALSE,0);

  SendMessage(hwnd,SCI_ASSIGNCMDKEY,(SCK_NEXT + (SCMOD_CTRL << 16)),SCI_PARADOWN);
  SendMessage(hwnd,SCI_ASSIGNCMDKEY,(SCK_PRIOR + (SCMOD_CTRL << 16)),SCI_PARAUP);
  SendMessage(hwnd,SCI_ASSIGNCMDKEY,(SCK_NEXT + ((SCMOD_CTRL | SCMOD_SHIFT) << 16)),SCI_PARADOWNEXTEND);
  SendMessage(hwnd,SCI_ASSIGNCMDKEY,(SCK_PRIOR + ((SCMOD_CTRL | SCMOD_SHIFT) << 16)),SCI_PARAUPEXTEND);
  SendMessage(hwnd,SCI_ASSIGNCMDKEY,(SCK_HOME + (0 << 16)),SCI_VCHOMEWRAP);
  SendMessage(hwnd,SCI_ASSIGNCMDKEY,(SCK_END + (0 << 16)),SCI_LINEENDWRAP);
  SendMessage(hwnd,SCI_ASSIGNCMDKEY,(SCK_HOME + (SCMOD_SHIFT << 16)),SCI_VCHOMEWRAPEXTEND);
  SendMessage(hwnd,SCI_ASSIGNCMDKEY,(SCK_END + (SCMOD_SHIFT << 16)),SCI_LINEENDWRAPEXTEND);

  // Init default values for printing
  EditPrintInit();

  //SciInitThemes(hwnd);

  return(hwnd);

}


//=============================================================================
//
//  EditSetNewText()
//
extern BOOL bFreezeAppTitle;
#include "DocTabs.h"

void EditSetNewText(HWND hwnd,char* lpstrText,DWORD cbText)
{
  bFreezeAppTitle = TRUE;

  if (SendMessage(hwnd,SCI_GETREADONLY,0,0))
    SendMessage(hwnd,SCI_SETREADONLY,FALSE,0);

  SendMessage(hwnd,SCI_CANCEL,0,0);
  SendMessage(hwnd,SCI_SETUNDOCOLLECTION,0,0);
  SendMessage(hwnd,SCI_EMPTYUNDOBUFFER,0,0);
  SendMessage(hwnd,SCI_CLEARALL,0,0);
  SendMessage(hwnd,SCI_MARKERDELETEALL,(WPARAM)-1,0);
  SendMessage(hwnd,SCI_SETSCROLLWIDTH,2048,0);
  SendMessage(hwnd,SCI_SETXOFFSET,0,0);

  FileVars_Apply(hwnd,&fvCurFile);

  if (cbText > 0)
    SendMessage(hwnd,SCI_ADDTEXT,cbText,(LPARAM)lpstrText);

  SendMessage(hwnd,SCI_SETUNDOCOLLECTION,1,0);
  SendMessage(hwnd,EM_EMPTYUNDOBUFFER,0,0);
  SendMessage(hwnd,SCI_SETSAVEPOINT,0,0);
  SendMessage(hwnd,SCI_GOTOPOS,0,0);
  SendMessage(hwnd,SCI_CHOOSECARETX,0,0);

  bFreezeAppTitle = FALSE;
}


//=============================================================================
//
//  EditConvertText()
//
static BOOL ConvertBuffer(HWND hwnd,UINT page,char *text,int length)
{
  if (!DocCandidate()) return FALSE;
  const sptr_t pointer = boundDoc->pointer;
  const UINT_PTR id = boundDoc->id;
  *boundDoc = *activeDoc;
  boundDoc->pointer = pointer;
  boundDoc->id = id;
  boundDoc->next = NULL;
  boundDoc->view.ranges = NULL;
  boundDoc->view.folds = NULL;
  boundDoc->view.foldCount = 0;
  boundDoc->converted = length || DocDirty(activeDoc);
  SendMessage(hwnd,SCI_SETCODEPAGE,page,0);
  SendMessage(hwnd,SCI_SETEOLMODE,boundDoc->eol,0);
  EditSetNewText(hwnd,text,length);
  Style_SetLexer(hwnd,pLexCurrent);
  if (SendMessage(hwnd,SCI_GETLENGTH,0,0) != length || SendMessage(hwnd,SCI_GETCODEPAGE,0,0) != page) {
    DocRollback();
    return FALSE;
  }
  return DocCommit(TRUE);
}

BOOL EditConvertText(HWND hwnd,UINT cpSource,UINT cpDest,BOOL bSetSavePoint)
{
  struct TextRange tr = { { 0, -1 }, NULL };
  int length, cbText, cbwText;
  char *pchText;
  WCHAR *pwchText;

  if (cpSource == cpDest)
    return(TRUE);

  length = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);

  if (!length) return ConvertBuffer(hwnd,cpDest,"",0);
  {
    BOOL bDefaultCharUsed = FALSE;
    SIZE_T cbBuf1 = (SIZE_T)length * 5 + 2;
    SIZE_T cbBuf2 = (SIZE_T)length * 3 + 2;

    pchText = GlobalAlloc(GPTR,cbBuf1);
    if (!pchText) {
      MsgBox(MBWARN,IDS_ERR_CONVERT_MEMORY);
      return(FALSE);
    }

    tr.lpstrText = pchText;
    SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr);

    pwchText = GlobalAlloc(GPTR,cbBuf2);
    if (!pwchText) {
      GlobalFree(pchText);
      MsgBox(MBWARN,IDS_ERR_CONVERT_MEMORY);
      return(FALSE);
    }
    cbwText  = MultiByteToWideChar(cpSource,0,pchText,length,pwchText,
                 (int)(cbBuf2 / sizeof(WCHAR)));
    if (cbwText <= 0) {
      GlobalFree(pchText);
      GlobalFree(pwchText);
      MsgBox(MBWARN,IDS_ERR_CONVERT_MEMORY);
      return(FALSE);
    }

    // Warn before silently replacing characters the target encoding cannot
    // represent (e.g. emoji when switching to a legacy 8-bit code page).
    cbText = WideCharToMultiByte(cpDest,WC_NO_BEST_FIT_CHARS,pwchText,cbwText,
               pchText,(int)cbBuf1,NULL,&bDefaultCharUsed);
    if (cbText == 0) {
      // probe not supported for this code page (UTF-8, UTF-7, GB18030, ...)
      bDefaultCharUsed = FALSE;
      cbText = WideCharToMultiByte(cpDest,0,pwchText,cbwText,pchText,(int)cbBuf1,NULL,NULL);
    }
    else if (bDefaultCharUsed) {
      if (InfoBox(MBOKCANCEL,L"MsgConv3",IDS_ERR_UNICODE2) != IDOK) {
        GlobalFree(pchText);
        GlobalFree(pwchText);
        return(FALSE);
      }
      // user accepted the loss: redo allowing best-fit mappings
      cbText = WideCharToMultiByte(cpDest,0,pwchText,cbwText,pchText,(int)cbBuf1,NULL,NULL);
    }

    if (cbText <= 0 || LG_DocTooLarge((ULONGLONG)cbText)) {
      GlobalFree(pchText);
      GlobalFree(pwchText);
      MsgBox(MBWARN,IDS_ERR_CONVERT_MEMORY);
      return(FALSE);
    }

    GlobalFree(pwchText);
    BOOL ok = ConvertBuffer(hwnd,cpDest,pchText,cbText);
    GlobalFree(pchText);
    return ok;
  }
}


//=============================================================================
//
//  EditSetNewEncoding()
//
BOOL EditSetNewEncoding(HWND hwnd,int iCurrentEncoding,int iNewEncoding,BOOL bNoUI,BOOL bSetSavePoint) {

  if (iCurrentEncoding != iNewEncoding) {

    if ((iCurrentEncoding == CPI_DEFAULT && iNewEncoding == CPI_DEFAULT) ||
        (iCurrentEncoding != CPI_DEFAULT && iNewEncoding != CPI_DEFAULT))
      return(TRUE);

    if (SendMessage(hwnd,SCI_GETLENGTH,0,0) == 0) {

      BOOL bIsEmptyUndoHistory =
        (SendMessage(hwnd,SCI_CANUNDO,0,0) == 0 && SendMessage(hwnd,SCI_CANREDO,0,0) == 0);

      if ((iCurrentEncoding == CPI_DEFAULT || iNewEncoding == CPI_DEFAULT) &&
          (bNoUI || bIsEmptyUndoHistory || InfoBox(MBYESNO,L"MsgConv2",IDS_ASK_ENCODING2) == IDYES)) {

        return EditConvertText(hwnd,
          (mEncoding[iCurrentEncoding].uFlags & NCP_DEFAULT) ? iDefaultCodePage : SC_CP_UTF8,
          (mEncoding[iNewEncoding].uFlags & NCP_DEFAULT) ? iDefaultCodePage : SC_CP_UTF8,
          bSetSavePoint);
      }

      else
        return(FALSE);
    }

    else if ((iCurrentEncoding == CPI_DEFAULT || iNewEncoding == CPI_DEFAULT) &&
              (bNoUI || InfoBox(MBYESNO,L"MsgConv1",IDS_ASK_ENCODING) == IDYES)) {

      BeginWaitCursor();

      BOOL converted = EditConvertText(hwnd,
        (mEncoding[iCurrentEncoding].uFlags & NCP_DEFAULT) ? iDefaultCodePage : SC_CP_UTF8,
        (mEncoding[iNewEncoding].uFlags & NCP_DEFAULT) ? iDefaultCodePage : SC_CP_UTF8,
        FALSE);

      EndWaitCursor();
      return converted;
    }

    else
      return(FALSE);
  }

  else
    return(FALSE);
}


//=============================================================================
//
//  EditGetClipboardText()
//
char* EditGetClipboardText(HWND hwnd)
{
  HANDLE hmem;
  WCHAR *pwch;
  char  *pmch;
  char  *ptmp;
  int    wlen, mlen, mlen2;
  UINT   codepage;
  int    eolmode;

  if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(GetParent(hwnd)))
    return(NULL);

  hmem = GetClipboardData(CF_UNICODETEXT);
  pwch = GlobalLock(hmem);

  wlen = lstrlenW(pwch);

  codepage = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);
  eolmode  = (int)SendMessage(hwnd,SCI_GETEOLMODE,0,0);

  mlen = WideCharToMultiByte(codepage,0,pwch,wlen + 1,NULL,0,0,0) - 1;
  pmch = LocalAlloc(LPTR,mlen + 1);
  if (pmch)
    WideCharToMultiByte(codepage,0,pwch,wlen + 1,pmch,mlen + 1,NULL,NULL);

  ptmp = LocalAlloc(LPTR,mlen * 2 + 1);
  if (ptmp) {
    char *s = pmch;
    char *d = ptmp;
    int i;

    for (i = 0; (i < mlen) && (*s != 0); i++) {
      if (*s == '\n' || *s == '\r') {
        if (eolmode == SC_EOL_CR) {
          *d++ = '\r';
        } else if (eolmode == SC_EOL_LF) {
          *d++ = '\n';
        } else { // eolmode == SC_EOL_CRLF
          *d++ = '\r';
          *d++ = '\n';
        }
        if ((*s == '\r') && (i+1 < mlen) && (*(s+1) == '\n')) {
          i++;
          s++;
        }
        s++;
      } else {
        *d++ = *s++;
      }
    }
    *d++ = 0;
    mlen2 = (int)(d - ptmp) - 1;

    LocalFree(pmch);
    pmch = LocalAlloc(LPTR,mlen2 + 1);
    lstrcpyA(pmch,ptmp);
    LocalFree(ptmp);
  }

  GlobalUnlock(hmem);
  CloseClipboard();

  return(pmch);
}


//=============================================================================
//
//  EditCopyAppend()
//
BOOL EditCopyAppend(HWND hwnd)
{
  HANDLE hOld;
  WCHAR  *pszOld;

  HANDLE hNew;
  WCHAR  *pszNew;

  char  *pszText;
  int   cchTextW;
  WCHAR *pszTextW;

  WCHAR *pszSep = L"\r\n\r\n";

  UINT  uCodePage;

  int iCurPos;
  int iAnchorPos;

  if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
    SendMessage(hwnd,SCI_COPY,0,0);
    return(TRUE);
  }

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos != iAnchorPos) {

    if (SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {
      MsgBox(MBINFO,IDS_SELRECT);
      return(FALSE);
    }

    else {
      int iSelCount =
        (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0) -
        (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);

      pszText = LocalAlloc(LPTR,iSelCount + 1);
      (int)SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)pszText);
    }
  }

  else {
    int cchText = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
    pszText = LocalAlloc(LPTR,cchText + 1);
    SendMessage(hwnd,SCI_GETTEXT,(int)LocalSize(pszText),(LPARAM)pszText);
  }

  uCodePage = (SendMessage(hwnd,SCI_GETCODEPAGE,0,0) == SC_CP_UTF8) ? CP_UTF8 : CP_ACP;

  cchTextW = MultiByteToWideChar(uCodePage,0,pszText,-1,NULL,0);
  if (cchTextW > 0) {
    pszTextW = LocalAlloc(LPTR,sizeof(WCHAR)*(lstrlen(pszSep) + cchTextW + 1));
    lstrcpy(pszTextW,pszSep);
    MultiByteToWideChar(uCodePage,0,pszText,-1,StrEnd(pszTextW),(int)LocalSize(pszTextW)/sizeof(WCHAR));
  }
  else {
    pszTextW = L"";
  }

  LocalFree(pszText);

  if (!OpenClipboard(GetParent(hwnd))) {
    LocalFree(pszTextW);
    return(FALSE);
  }

  hOld   = GetClipboardData(CF_UNICODETEXT);
  pszOld = GlobalLock(hOld);

  hNew = GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,
           sizeof(WCHAR) * (lstrlen(pszOld) + lstrlen(pszTextW) + 1));
  pszNew = GlobalLock(hNew);

  lstrcpy(pszNew,pszOld);
  lstrcat(pszNew,pszTextW);

  GlobalUnlock(hNew);
  GlobalUnlock(hOld);

  EmptyClipboard();
  SetClipboardData(CF_UNICODETEXT,hNew);
  CloseClipboard();

  return(TRUE);
}


//=============================================================================
//
//  EditDetectEOLMode() - moved here to handle Unicode files correctly
//
int EditDetectEOLMode(HWND hwnd,char* lpData,SIZE_T cbData)
{
  int iEOLMode = iLineEndings[iDefaultEOLMode];
  char *cp = (char*)lpData;

  if (!cp)
    return (iEOLMode);

  while (*cp && (*cp != '\x0D' && *cp != '\x0A')) cp++;

  if (*cp == '\x0D' && *(cp+1) == '\x0A')
    iEOLMode = SC_EOL_CRLF;
  else if (*cp == '\x0D' && *(cp+1) != '\x0A')
    iEOLMode = SC_EOL_CR;
  else if (*cp == '\x0A')
    iEOLMode = SC_EOL_LF;

  return (iEOLMode);
}



//=============================================================================
//
//  Encoding Helper Functions
//
void Encoding_InitDefaults() {
  wsprintf(wchANSI,L" (%i)",GetACP());
  mEncoding[CPI_OEM].uCodePage = GetOEMCP();
  wsprintf(wchOEM,L" (%i)",mEncoding[CPI_OEM].uCodePage);
}


int Encoding_MapIniSetting(BOOL bLoad,int iSetting) {
  if (bLoad) {
    switch (iSetting) {
      case 0: return CPI_DEFAULT;
      case 1: return CPI_UNICODEBOM;
      case 2: return CPI_UNICODEBEBOM;
      case 3: return CPI_UTF8;
      case 4: return CPI_UTF8SIGN;
      case 5: return CPI_OEM;
      case 6: return CPI_UNICODE;
      case 7: return CPI_UNICODEBE;
      case 8: return CPI_UTF7;
      default: {
        int i;
        for (i = CPI_UTF7 + 1; i < COUNTOF(mEncoding); i++) {
          if (mEncoding[i].uCodePage == (UINT)iSetting && Encoding_IsValid(i))
            return(i);
        }
        return CPI_DEFAULT;
      }
    }
  }
  else {
    switch (iSetting) {
      case CPI_DEFAULT:      return 0;
      case CPI_UNICODEBOM:   return 1;
      case CPI_UNICODEBEBOM: return 2;
      case CPI_UTF8:         return 3;
      case CPI_UTF8SIGN:     return 4;
      case CPI_OEM:          return 5;
      case CPI_UNICODE:      return 6;
      case CPI_UNICODEBE:    return 7;
      case CPI_UTF7:         return 8;
      default:               return(mEncoding[iSetting].uCodePage);
    }
  }
}


void Encoding_GetLabel(int iEncoding) {
  if (mEncoding[iEncoding].wchLabel[0] == 0) {
    WCHAR *pwsz;
    WCHAR wch[256] = L"";
    GetString(mEncoding[iEncoding].idsName,wch,COUNTOF(wch));
    if (pwsz = StrChr(wch,L';')) {
      if (pwsz = StrChr(CharNext(pwsz),L';')) {
        pwsz = CharNext(pwsz);
      }
    }
    if (!pwsz)
      pwsz = wch;
    StrCpyN(mEncoding[iEncoding].wchLabel,pwsz,COUNTOF(mEncoding[iEncoding].wchLabel));
  }
}


int Encoding_MatchW(LPCWSTR pwszTest) {
  char tchTest[256];
  WideCharToMultiByte(CP_ACP,0,pwszTest,-1,tchTest,COUNTOF(tchTest),NULL,NULL);
  return(Encoding_MatchA(tchTest));
}


int Encoding_MatchA(char *pchTest) {
  int i;
  char  chTest[256];
  char *pchSrc = pchTest;
  char *pchDst = chTest;
  *pchDst++ = ',';
  while (*pchSrc) {
    if (IsCharAlphaNumericA(*pchSrc))
      *pchDst++ = *CharLowerA(pchSrc);
    pchSrc++;
  }
  *pchDst++ = ',';
  *pchDst = 0;
  for (i = 0; i < COUNTOF(mEncoding); i++) {
    if (StrStrIA(mEncoding[i].pszParseNames,chTest)) {
      CPINFO cpi;
      if ((mEncoding[i].uFlags & NCP_INTERNAL) ||
          IsValidCodePage(mEncoding[i].uCodePage) &&
          GetCPInfo(mEncoding[i].uCodePage,&cpi))
        return(i);
      else
        return(-1);
    }
  }
  return(-1);
}


BOOL Encoding_IsValid(int iTestEncoding) {
  CPINFO cpi;
  if (iTestEncoding >= 0 &&
      iTestEncoding < COUNTOF(mEncoding)) {
    if  ((mEncoding[iTestEncoding].uFlags & NCP_INTERNAL) ||
          IsValidCodePage(mEncoding[iTestEncoding].uCodePage) &&
          GetCPInfo(mEncoding[iTestEncoding].uCodePage,&cpi)) {
      return(TRUE);
    }
  }
  return(FALSE);
}


typedef struct _ee {
  int    id;
  WCHAR  wch[256];
} ENCODINGENTRY, *PENCODINGENTRY;

int CmpEncoding(const void *s1, const void *s2) {
  return StrCmp(((PENCODINGENTRY)s1)->wch,((PENCODINGENTRY)s2)->wch);
}

// Most recently picked encodings, newest first; -1 = empty slot.
int iRecentEncodings[ENC_RECENT_MAX] = { -1, -1, -1, -1, -1 };

void Encoding_AddRecent(int id)
{
  int i, j;
  if (!Encoding_IsValid(id))
    return;
  for (i = 0; i < ENC_RECENT_MAX - 1 && iRecentEncodings[i] != id; i++)
    ;
  for (j = i; j > 0; j--)
    iRecentEncodings[j] = iRecentEncodings[j - 1];
  iRecentEncodings[0] = id;
}

void Encoding_LoadRecent(LPCWSTR psz)
{
  int i, n = 0;
  for (i = 0; i < ENC_RECENT_MAX; i++)
    iRecentEncodings[i] = -1;
  while (psz && *psz && n < ENC_RECENT_MAX) {
    int v = StrToInt(psz);
    if (Encoding_IsValid(v))
      iRecentEncodings[n++] = v;
    psz = StrChr(psz,L',');
    if (psz)
      psz++;
  }
}

void Encoding_SaveRecent(LPWSTR psz,int cch)
{
  int i;
  *psz = 0;
  for (i = 0; i < ENC_RECENT_MAX && iRecentEncodings[i] >= 0; i++) {
    WCHAR t[16];
    wsprintf(t,i ? L",%i" : L"%i",iRecentEncodings[i]);
    StrCatN(psz,t,cch);
  }
}

static void Encoding_ListLabel(int id,const WCHAR *wchRes,int idGuessed,WCHAR *wchBuf,int cch)
{
  const WCHAR *pwsz;
  WCHAR *p;
  if ((pwsz = StrChr(wchRes,L';')) != NULL) {
    StrCpyN(wchBuf,CharNext(pwsz),cch);
    if ((p = StrChr(wchBuf,L';')) != NULL)
      *p = 0;
  }
  else
    StrCpyN(wchBuf,wchRes,cch);

  if (id == CPI_DEFAULT)
    StrCatN(wchBuf,wchANSI,cch);
  else if (id == CPI_OEM)
    StrCatN(wchBuf,wchOEM,cch);

  if (id == idGuessed) {
    WCHAR wchGuess[64];
    GetString(IDS_ENCODING_GUESSED,wchGuess,COUNTOF(wchGuess));
    StrCatN(wchBuf,wchGuess,cch);
  }
}

void Encoding_AddToListView(HWND hwnd,int idSel,int idGuessed,BOOL bRecodeOnly)
{
  Encoding_FillListView(hwnd,idSel,idGuessed,bRecodeOnly,NULL);
}

// pszFilter: case-insensitive substring; recent encodings are listed first
// only when no filter is active.
void Encoding_FillListView(HWND hwnd,int idSel,int idGuessed,BOOL bRecodeOnly,LPCWSTR pszFilter)
{
  int i, pass;
  int iSelItem = -1;
  LVITEM lvi;
  WCHAR wchBuf[256], wchRecent[16];
  BOOL bFilter = pszFilter && *pszFilter;

  PENCODINGENTRY pEE = LocalAlloc(LPTR,COUNTOF(mEncoding) * sizeof(ENCODINGENTRY));
  for (i = 0; i < COUNTOF(mEncoding); i++) {
    pEE[i].id = i;
    GetString(mEncoding[i].idsName,pEE[i].wch,COUNTOF(pEE[i].wch));
  }
  qsort(pEE,COUNTOF(mEncoding),sizeof(ENCODINGENTRY),CmpEncoding);
  GetString(IDS_ENCODING_RECENT,wchRecent,COUNTOF(wchRecent));

  SendMessage(hwnd,WM_SETREDRAW,FALSE,0);
  ListView_DeleteAllItems(hwnd);

  ZeroMemory(&lvi,sizeof(LVITEM));
  lvi.mask = LVIF_PARAM | LVIF_TEXT | LVIF_IMAGE;
  lvi.pszText = wchBuf;

  for (pass = bFilter ? 1 : 0; pass < 2; pass++) {
    int n = (pass == 0) ? ENC_RECENT_MAX : COUNTOF(mEncoding);
    for (i = 0; i < n; i++) {

      int id;
      CPINFO cpi;
      const WCHAR *wchRes = NULL;

      if (pass == 0) {
        int k;
        id = iRecentEncodings[i];
        if (id < 0)
          break;
        for (k = 0; k < COUNTOF(mEncoding); k++)
          if (pEE[k].id == id) { wchRes = pEE[k].wch; break; }
        if (!wchRes)
          continue;
      }
      else {
        id = pEE[i].id;
        wchRes = pEE[i].wch;
      }
      if (bRecodeOnly && !(mEncoding[id].uFlags & NCP_RECODE))
        continue;

      if (pass == 0) {
        WCHAR wchLabel[240];
        Encoding_ListLabel(id,wchRes,idGuessed,wchLabel,COUNTOF(wchLabel));
        StrCpyN(wchBuf,wchRecent,COUNTOF(wchBuf));
        StrCatN(wchBuf,wchLabel,COUNTOF(wchBuf));
      }
      else
        Encoding_ListLabel(id,wchRes,idGuessed,wchBuf,COUNTOF(wchBuf));

      if (bFilter && !StrStrI(wchBuf,pszFilter) && !StrStrI(wchRes,pszFilter)) {
        // also match the bare code page number, e.g. "936"
        WCHAR wchCp[16];
        wsprintf(wchCp,L"%u",mEncoding[id].uCodePage);
        if (!mEncoding[id].uCodePage || StrCmp(wchCp,pszFilter) != 0)
          continue;
      }

      lvi.iItem = ListView_GetItemCount(hwnd);

      if ((mEncoding[id].uFlags & NCP_INTERNAL) ||
          (IsValidCodePage(mEncoding[id].uCodePage) &&
          GetCPInfo(mEncoding[id].uCodePage,&cpi)))
        lvi.iImage = 0;
      else
        lvi.iImage = 1;

      lvi.lParam = (LPARAM)id;
      ListView_InsertItem(hwnd,&lvi);

      if (idSel == id && iSelItem == -1)
        iSelItem = lvi.iItem;
    }
  }

  LocalFree(pEE);
  SendMessage(hwnd,WM_SETREDRAW,TRUE,0);
  InvalidateRect(hwnd,NULL,TRUE);

  if (bFilter && iSelItem == -1 && ListView_GetItemCount(hwnd) > 0)
    iSelItem = 0;

  if (iSelItem != -1) {
    ListView_SetItemState(hwnd,iSelItem,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    ListView_EnsureVisible(hwnd,iSelItem,FALSE);
  }
  else {
    ListView_SetItemState(hwnd,0,LVIS_FOCUSED,LVIS_FOCUSED);
    ListView_EnsureVisible(hwnd,0,FALSE);
  }
}


BOOL Encoding_GetFromListView(HWND hwnd,int *pidEncoding)
{
  LVITEM lvi;

  lvi.iItem = ListView_GetNextItem(hwnd,-1,LVNI_ALL | LVNI_SELECTED);
  lvi.iSubItem = 0;
  lvi.mask = LVIF_PARAM;

  if (ListView_GetItem(hwnd,&lvi)) {
    if (Encoding_IsValid((int)lvi.lParam)) {
      *pidEncoding = (int)lvi.lParam;
      return (TRUE);
    }
    else
      MsgBox(MBINFO,IDS_ERR_ENCODINGNA);
  }
  return(FALSE);
}


void Encoding_AddToComboboxEx(HWND hwnd,int idSel,BOOL bRecodeOnly)
{
  int i;
  int iSelItem = -1;
  COMBOBOXEXITEM cbei;
  WCHAR wchBuf[256];

  PENCODINGENTRY pEE = LocalAlloc(LPTR,COUNTOF(mEncoding) * sizeof(ENCODINGENTRY));
  for (i = 0; i < COUNTOF(mEncoding); i++) {
    pEE[i].id = i;
    GetString(mEncoding[i].idsName,pEE[i].wch,COUNTOF(pEE[i].wch));
  }
  qsort(pEE,COUNTOF(mEncoding),sizeof(ENCODINGENTRY),CmpEncoding);

  ZeroMemory(&cbei,sizeof(COMBOBOXEXITEM));
  cbei.mask = CBEIF_TEXT | CBEIF_IMAGE | CBEIF_SELECTEDIMAGE | CBEIF_LPARAM;
  cbei.pszText = wchBuf;
  cbei.cchTextMax = COUNTOF(wchBuf);
  cbei.iImage = 0;
  cbei.iSelectedImage = 0;

  for (i = 0; i < COUNTOF(mEncoding); i++) {

    int id = pEE[i].id;
    if (!bRecodeOnly || (mEncoding[id].uFlags & NCP_RECODE)) {

      CPINFO cpi;
      WCHAR *pwsz;

      cbei.iItem = SendMessage(hwnd,CB_GETCOUNT,0,0);

      if (pwsz = StrChr(pEE[i].wch,L';')) {
        StrCpyN(wchBuf,CharNext(pwsz),COUNTOF(wchBuf));
        if (pwsz = StrChr(wchBuf,L';'))
          *pwsz = 0;
      }
      else
        StrCpyN(wchBuf,pEE[i].wch,COUNTOF(wchBuf));

      if (id == CPI_DEFAULT)
        StrCatN(wchBuf,wchANSI,COUNTOF(wchBuf));
      else if (id == CPI_OEM)
        StrCatN(wchBuf,wchOEM,COUNTOF(wchBuf));

      if ((mEncoding[id].uFlags & NCP_INTERNAL) ||
          (IsValidCodePage(mEncoding[id].uCodePage) &&
          GetCPInfo(mEncoding[id].uCodePage,&cpi)))
        cbei.iImage = 0;
      else
        cbei.iImage = 1;

      cbei.lParam = (LPARAM)id;
      SendMessage(hwnd,CBEM_INSERTITEM,0,(LPARAM)&cbei);

      if (idSel == id)
        iSelItem = (int)cbei.iItem;
    }
  }

  LocalFree(pEE);

  if (iSelItem != -1)
    SendMessage(hwnd,CB_SETCURSEL,(WPARAM)iSelItem,0);
}


BOOL Encoding_GetFromComboboxEx(HWND hwnd,int *pidEncoding)
{
  COMBOBOXEXITEM cbei;

  cbei.iItem = SendMessage(hwnd,CB_GETCURSEL,0,0);
  cbei.mask = CBEIF_LPARAM;

  if (SendMessage(hwnd,CBEM_GETITEM,0,(LPARAM)&cbei)) {
    if (Encoding_IsValid((int)cbei.lParam)) {
      *pidEncoding = (int)cbei.lParam;
      return (TRUE);
    }
    else
      MsgBox(MBINFO,IDS_ERR_ENCODINGNA);
  }
  return(FALSE);
}


static BOOL IsMultiByteUTF8Text(const char* pBuffer,int cb);


BOOL IsUnicode(const char* pBuffer,int cb,LPBOOL lpbBOM,LPBOOL lpbReverse)
{
  int i = 0xFFFF;
  BOOL bIsTextUnicode;

  BOOL bHasBOM;
  BOOL bHasRBOM;

  if (!pBuffer || cb < 2)
    return FALSE;

  if (!bSkipUnicodeDetection)
    bIsTextUnicode = IsTextUnicode(pBuffer,cb,&i);
  else
    bIsTextUnicode = FALSE;

  bHasBOM  = (*((UNALIGNED PWCHAR)pBuffer) == 0xFEFF);
  bHasRBOM = (*((UNALIGNED PWCHAR)pBuffer) == 0xFFFE);

  if (i == 0xFFFF) // i doesn't seem to have been modified ...
    i = 0;

  if (bIsTextUnicode || bHasBOM || bHasRBOM ||
        ((i & (IS_TEXT_UNICODE_UNICODE_MASK | IS_TEXT_UNICODE_REVERSE_MASK)) &&
       !((i & IS_TEXT_UNICODE_UNICODE_MASK) && (i & IS_TEXT_UNICODE_REVERSE_MASK)) &&
        !(i & IS_TEXT_UNICODE_ODD_LENGTH) &&
        !(i & IS_TEXT_UNICODE_ILLEGAL_CHARS && !(i & IS_TEXT_UNICODE_REVERSE_SIGNATURE)) &&
        !((i & IS_TEXT_UNICODE_REVERSE_MASK) == IS_TEXT_UNICODE_REVERSE_STATISTICS) &&
        !IsMultiByteUTF8Text(pBuffer,cb))) {

    if (lpbBOM)
      *lpbBOM = (bHasBOM || bHasRBOM ||
        (i & (IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_REVERSE_SIGNATURE)))
          ? TRUE : FALSE;

    if (lpbReverse)
      *lpbReverse = bHasRBOM || (!bHasBOM && (i & IS_TEXT_UNICODE_REVERSE_MASK));

    return TRUE;
  }

  else

    return FALSE;
}


// A NUL-free buffer that is valid UTF-8 and contains at least one non-ASCII
// (>= 0x80) byte is UTF-8 text, never BOM-less UTF-16. This vetoes the weak
// statistical Unicode heuristic, which can misfire on multibyte UTF-8.
static BOOL IsMultiByteUTF8Text(const char* pBuffer,int cb)
{
  int i;
  BOOL bMultiByte = FALSE;

  if (!IsUTF8(pBuffer,cb))
    return FALSE;

  for (i = 0; i < cb; i++) {
    if (pBuffer[i] == '\0')
      return FALSE;
    if ((unsigned char)pBuffer[i] >= 0x80)
      bMultiByte = TRUE;
  }

  return bMultiByte;
}


BOOL IsUTF8(const char* pTest,int nLength)
{
  static int byte_class_table[256] = {
  /*       00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F  */
  /* 00 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  /* 10 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  /* 20 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  /* 30 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  /* 40 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  /* 50 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  /* 60 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  /* 70 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  /* 80 */ 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
  /* 90 */ 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
  /* A0 */ 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3,
  /* B0 */ 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3,
  /* C0 */ 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
  /* D0 */ 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
  /* E0 */ 6, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 8, 7, 7,
  /* F0 */ 9,10,10,10,11, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4
  /*       00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F  */ };

  /* state table */
  typedef enum {
    kSTART = 0,kA,kB,kC,kD,kE,kF,kG,kERROR,kNumOfStates } utf8_state;

  static utf8_state state_table[] = {
  /*                            kSTART, kA,     kB,     kC,     kD,     kE,     kF,     kG,     kERROR */
  /* 0x00-0x7F: 0            */ kSTART, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR,
  /* 0x80-0x8F: 1            */ kERROR, kSTART, kA,     kERROR, kA,     kB,     kERROR, kB,     kERROR,
  /* 0x90-0x9f: 2            */ kERROR, kSTART, kA,     kERROR, kA,     kB,     kB,     kERROR, kERROR,
  /* 0xa0-0xbf: 3            */ kERROR, kSTART, kA,     kA,     kERROR, kB,     kB,     kERROR, kERROR,
  /* 0xc0-0xc1, 0xf5-0xff: 4 */ kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR,
  /* 0xc2-0xdf: 5            */ kA,     kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR,
  /* 0xe0: 6                 */ kC,     kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR,
  /* 0xe1-0xec, 0xee-0xef: 7 */ kB,     kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR,
  /* 0xed: 8                 */ kD,     kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR,
  /* 0xf0: 9                 */ kF,     kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR,
  /* 0xf1-0xf3: 10           */ kE,     kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR,
  /* 0xf4: 11                */ kG,     kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR, kERROR };

  #define BYTE_CLASS(b) (byte_class_table[(unsigned char)b])
  #define NEXT_STATE(b,cur) (state_table[(BYTE_CLASS(b) * kNumOfStates) + (cur)])

    utf8_state current = kSTART;
    int i;

    const char* pt = pTest;
    int len = nLength;

    for(i = 0; i < len ; i++, pt++) {

      current = NEXT_STATE(*pt,current);
      if (kERROR == current)
        break;
      }

    return (current == kSTART) ? TRUE : FALSE;
  }


BOOL IsUTF7(const char* pTest,int nLength)
{
  int i;
  const char *pt = pTest;

  for (i = 0; i < nLength; i++) {
    if (*pt & 0x80 || !*pt)
      return FALSE;
    pt++;
  }

  return TRUE;
}


//
//  DetectEncodingFromFile()
//
//  Guesses a file's encoding by reading a bounded prefix of it (at most
//  DETECT_ENCODING_MAX_BYTES, like VS Code's auto-guess limit), using
//  deterministic checks first and statistical/round-trip candidates last:
//
//    1. BOM               -> UTF-8 / UTF-16LE / UTF-16BE
//    2. NUL bytes         -> UTF-16LE / UTF-16BE / binary (system default)
//    3. valid UTF-8       -> UTF-8
//    4. candidate 8-bit   -> strict decode + byte round-trip
//    5. fallback          -> system default code page
//
//  Returns an index into mEncoding[], or -1 if the file cannot be read.
//
#define DETECT_ENCODING_MAX_BYTES (64 * 1024)

// Strictly decode and re-encode; only accept when the bytes survive unchanged.
// cbMaxTrim lets a prefix that was cut mid-character still match.
static BOOL Encoding_TryCodePageRoundTrip(UINT uCodePage,const char* pData,
                                          int cbData,int cbMaxTrim)
{
  DWORD  dwFlags = 0;
  int    trim;

  // MB_ERR_INVALID_CHARS is only supported for the DBCS/UTF code pages
  switch (uCodePage) {
    case 932: case 936: case 949: case 950: case 1361: case 54936: case 65001:
    case 50220: case 50221: case 50222: case 50225:
    case 50227: case 50229: case 51932: case 51936: case 51949:
      dwFlags = MB_ERR_INVALID_CHARS;
      break;
    default:
      dwFlags = 0;
      break;
  }

  for (trim = 0; trim <= cbMaxTrim; trim++) {
    int    n = cbData - trim;
    int    cchWide, cbBack;
    LPWSTR lpWide;
    char*  pBack;

    if (n < 1)
      break;

    cchWide = MultiByteToWideChar(uCodePage,dwFlags,pData,n,NULL,0);
    if (cchWide <= 0)
      continue;

    lpWide = LocalAlloc(LPTR,(cchWide + 1) * sizeof(WCHAR));
    if (!lpWide)
      return FALSE;

    if (MultiByteToWideChar(uCodePage,dwFlags,pData,n,lpWide,cchWide) == cchWide) {
      cbBack = WideCharToMultiByte(uCodePage,0,lpWide,cchWide,NULL,0,NULL,NULL);
      if (cbBack == n) {
        pBack = LocalAlloc(LPTR,cbBack + 1);
        if (pBack) {
          if (WideCharToMultiByte(uCodePage,0,lpWide,cchWide,pBack,cbBack,NULL,NULL) == cbBack &&
              memcmp(pBack,pData,n) == 0) {
            LocalFree(pBack);
            LocalFree(lpWide);
            return TRUE;
          }
          LocalFree(pBack);
        }
      }
    }

    LocalFree(lpWide);
  }

  return FALSE;
}


int DetectEncodingFromFile(LPCWSTR lpszFile)
{
  HANDLE hFile;
  char*  pData;
  DWORD  cbData;
  int    iEncoding = -1;
  int    cbMaxTrim = 0;   // > 0 only when the prefix may end mid-character
  UINT   uCandidates[6];

  // candidate 8-bit encodings, tried in order (CJK users first)
  uCandidates[0] = GetACP();  // usually 936 (GBK) on Simplified Chinese systems
  uCandidates[1] = 936;       // GBK
  uCandidates[2] = 950;       // Big5
  uCandidates[3] = 932;       // Shift-JIS
  uCandidates[4] = 949;       // EUC-KR
  uCandidates[5] = 1252;      // windows-1252

  hFile = CreateFile(lpszFile,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
            NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
  if (hFile == INVALID_HANDLE_VALUE)
    return -1;

  pData = LocalAlloc(LPTR,DETECT_ENCODING_MAX_BYTES);
  if (!pData) {
    CloseHandle(hFile);
    return -1;
  }

  if (!ReadFile(hFile,pData,DETECT_ENCODING_MAX_BYTES,&cbData,NULL))
    cbData = 0;

  CloseHandle(hFile);

  // a full read means the file may be larger and cut mid-character
  if (cbData == DETECT_ENCODING_MAX_BYTES)
    cbMaxTrim = 3;

  if (cbData >= 2) {

    // 1. BOM
    if (pData[0] == (char)0xFF && pData[1] == (char)0xFE)
      iEncoding = CPI_UNICODEBOM;      // UTF-16LE with BOM
    else if (pData[0] == (char)0xFE && pData[1] == (char)0xFF)
      iEncoding = CPI_UNICODEBEBOM;    // UTF-16BE with BOM
    else if (cbData >= 3 && pData[0] == (char)0xEF && pData[1] == (char)0xBB && pData[2] == (char)0xBF)
      iEncoding = CPI_UTF8SIGN;        // UTF-8 with BOM

    if (iEncoding == -1) {

      // 2. NUL bytes: UTF-16 (ASCII-interleaved) vs binary
      DWORD i;
      DWORD nLE = 0;
      DWORD nBE = 0;
      DWORD nNUL = 0;
      DWORD nSample = (cbData < 512) ? cbData : 512;

      for (i = 0; i < nSample; i++) {
        if (pData[i] == '\0') {
          nNUL++;
          if (i & 1) nLE++;  // even byte non-zero, odd byte zero -> LE
          else       nBE++;  // even byte zero, odd byte non-zero -> BE
        }
      }

      if (nNUL > 0) {
        if (nLE * 2 >= nNUL && nLE >= nBE)
          iEncoding = CPI_UNICODE;     // UTF-16LE, no BOM
        else if (nBE * 2 >= nNUL && nBE > nLE)
          iEncoding = CPI_UNICODEBE;   // UTF-16BE, no BOM
        else
          iEncoding = CPI_DEFAULT;     // looks binary: system default
      }

      // 3. valid UTF-8
      else {
        int trim;
        for (trim = 0; trim <= cbMaxTrim; trim++) {
          int n = (int)cbData - trim;
          if (n >= 1 && IsUTF8(pData,n)) {
            iEncoding = CPI_UTF8;
            break;
          }
        }
      }

      if (iEncoding == -1) {

        // 4. candidate 8-bit encodings, strict decode + byte round-trip
        int c;
        for (c = 0; c < COUNTOF(uCandidates); c++) {
          int iEnc;
          // skip the built-in special slots (ANSI/OEM/Unicode/UTF-7), which
          // are not concrete codepage choices for an 8-bit guess
          for (iEnc = CPI_UTF7 + 1; iEnc < COUNTOF(mEncoding); iEnc++) {
            if (mEncoding[iEnc].uCodePage == uCandidates[c] &&
                !(mEncoding[iEnc].uFlags & NCP_INTERNAL))
              break;
          }
          if (iEnc >= COUNTOF(mEncoding))
            continue;

          if (Encoding_TryCodePageRoundTrip(uCandidates[c],pData,(int)cbData,cbMaxTrim)) {
            iEncoding = iEnc;
            break;
          }
        }

        // 5. fallback
        if (iEncoding == -1)
          iEncoding = CPI_DEFAULT;
      }
    }
  }
  else if (cbData > 0)
    iEncoding = CPI_DEFAULT;

  LocalFree(pData);

  return iEncoding;
}


#define IsUTF8Signature(p) \
          ((*(p+0) == '\xEF' && *(p+1) == '\xBB' && *(p+2) == '\xBF'))


#define UTF8StringStart(p) \
          (IsUTF8Signature(p)) ? (p+3) : (p)


/* byte length of UTF-8 sequence based on value of first byte.
   for UTF-16 (21-bit space), max. code length is 4, so we only need to look
   at 4 upper bits.
 */
static const INT utf8_lengths[16]=
{
    1,1,1,1,1,1,1,1,        /* 0000 to 0111 : 1 byte (plain ASCII) */
    0,0,0,0,                /* 1000 to 1011 : not valid */
    2,2,                    /* 1100, 1101 : 2 bytes */
    3,                      /* 1110 : 3 bytes */
    4                       /* 1111 :4 bytes */
};

/*++
Function :
    UTF8_mbslen_bytes [INTERNAL]

    Calculates the byte size of a NULL-terminated UTF-8 string.

Parameters :
    char *utf8_string : string to examine

Return value :
    size (in bytes) of a NULL-terminated UTF-8 string.
    -1 if invalid NULL-terminated UTF-8 string
--*/
static INT UTF8_mbslen_bytes(LPCSTR utf8_string)
{
    INT length=0;
    INT code_size;
    BYTE byte;

    while(*utf8_string)
    {
        byte=(BYTE)*utf8_string;

        if( (byte <= 0xF7) && (0 != (code_size = utf8_lengths[ byte >> 4 ])))
        {
            length+=code_size;
            utf8_string+=code_size;
        }
        else
        {
            /* we got an invalid byte value but need to count it,
               it will be later ignored during the string conversion */
            //WARN("invalid first byte value 0x%02X in UTF-8 sequence!\n",byte);
            length++;
            utf8_string++;
        }
    }
    length++; /* include NULL terminator */
    return length;
}

/*++
Function :
    UTF8_mbslen [INTERNAL]

    Calculates the character size of a NULL-terminated UTF-8 string.

Parameters :
    char *utf8_string : string to examine
    int byte_length : byte size of string

Return value :
    size (in characters) of a UTF-8 string.
    -1 if invalid UTF-8 string
--*/
static INT UTF8_mbslen(LPCSTR source, INT byte_length)
{
    INT wchar_length=0;
    INT code_size;
    BYTE byte;

    while(byte_length > 0)
    {
        byte=(BYTE)*source;

        /* UTF-16 can't encode 5-byte and 6-byte sequences, so maximum value
           for first byte is 11110111. Use lookup table to determine sequence
           length based on upper 4 bits of first byte */
        if ((byte <= 0xF7) && (0 != (code_size=utf8_lengths[ byte >> 4])))
        {
            /* 1 sequence == 1 character */
            wchar_length++;

            if(code_size==4)
                wchar_length++;

            source+=code_size;        /* increment pointer */
            byte_length-=code_size;   /* decrement counter*/
        }
        else
        {
            /*
               unlike UTF8_mbslen_bytes, we ignore the invalid characters.
               we only report the number of valid characters we have encountered
               to match the Windows behavior.
            */
            //WARN("invalid byte 0x%02X in UTF-8 sequence, skipping it!\n",
            //     byte);
            source++;
            byte_length--;
        }
    }
    return wchar_length;
}


//=============================================================================
//
//  Load-time detection via Enc_Detect (Settings: SmartEncodingDetect)
//
BOOL bSmartEncodingDetect = TRUE;

#define SMART_FALLBACK 0
#define SMART_LOADED   1
#define SMART_CANCEL   2

int Encoding_FindUtf32(BOOL bBE,BOOL bBOM)
{
  int i;
  for (i = 0; i < COUNTOF(mEncoding); i++) {
    UINT f = mEncoding[i].uFlags;
    if ((f & NCP_UTF32) && !!(f & NCP_UTF32_BE) == !!bBE && !!(f & NCP_UTF32_BOM) == !!bBOM)
      return i;
  }
  return CPI_UTF8;
}

static int Encoding_FindCodePage(UINT cp)
{
  int i;
  for (i = CPI_UTF7 + 1; i < COUNTOF(mEncoding); i++)
    if (mEncoding[i].uCodePage == cp && (mEncoding[i].uFlags & NCP_8BIT) && Encoding_IsValid(i))
      return i;
  return -1;
}

// UTF-32 bytes -> UTF-8 (caller frees with GlobalFree). Invalid units become U+FFFD.
// The output buffer grows as needed; it never allocates more than the editor can
// represent. A NULL result means *piReason == 1 (out of memory) or 2 (too large).
static char* Utf32ToUtf8(const BYTE *p,SIZE_T cb,BOOL bBE,SIZE_T *pcbOut,int *piReason)
{
  SIZE_T n = cb / 4, i, o = 0, cap = 64 * 1024;
  char *out;

  *piReason = 0;
  *pcbOut = 0;

  out = GlobalAlloc(GPTR,cap);
  if (!out) {
    *piReason = 1;   /* out of memory */
    return NULL;
  }

  for (i = 0; i < n; i++, p += 4) {
    UINT c = bBE ? ((UINT)p[0] << 24 | (UINT)p[1] << 16 | (UINT)p[2] << 8 | p[3])
                 : ((UINT)p[3] << 24 | (UINT)p[2] << 16 | (UINT)p[1] << 8 | p[0]);
    if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
      c = 0xFFFD;

    if (o + 4 > cap) {
      SIZE_T newCap = cap * 2;
      char *grown;
      if (newCap > LG_EDITOR_MAX_DOC + 4)
        newCap = (SIZE_T)LG_EDITOR_MAX_DOC + 4;
      if (newCap <= cap) {
        GlobalFree(out);
        *piReason = 2;   /* exceeds the editor's text limit */
        return NULL;
      }
      grown = GlobalReAlloc(out,newCap,GPTR);
      if (!grown) {
        GlobalFree(out);
        *piReason = 1;
        return NULL;
      }
      out = grown;
      cap = newCap;
    }

    if (c < 0x80)
      out[o++] = (char)c;
    else if (c < 0x800) {
      out[o++] = (char)(0xC0 | (c >> 6));
      out[o++] = (char)(0x80 | (c & 0x3F));
    }
    else if (c < 0x10000) {
      out[o++] = (char)(0xE0 | (c >> 12));
      out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
      out[o++] = (char)(0x80 | (c & 0x3F));
    }
    else {
      out[o++] = (char)(0xF0 | (c >> 18));
      out[o++] = (char)(0x80 | ((c >> 12) & 0x3F));
      out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
      out[o++] = (char)(0x80 | (c & 0x3F));
    }
  }
  *pcbOut = o;
  return out;
}

static BOOL FileHasEncodingTag(char *lpData,SIZE_T cbData)
{
  FILEVARS fv;
  FileVars_Init(lpData,cbData,&fv);
  return (fv.mask & FV_ENCODING) != 0;
}

//=============================================================================
//
//  EditEnsureStyledView()
//
//  Large documents are styled only as far as the visible area (plus half a
//  screen of margin). Styling the rest was costing one full lex pass per
//  keystroke, because a modification resets endStyled to the caret.
//
static BOOL EditIsLargeDocument(int iLength)
{
  ULONGLONG ullLimit;
  if (iLargeFileColouriseMB <= 0)
    return TRUE;
  ullLimit = (ULONGLONG)iLargeFileColouriseMB * 1024 * 1024;
  return (ULONGLONG)iLength >= ullLimit;
}

static int EditStyledViewEnd(HWND hwnd,int iCaret)
{
  int iFirst = (int)SendMessage(hwnd,SCI_GETFIRSTVISIBLELINE,0,0);
  int iLines = (int)SendMessage(hwnd,SCI_LINESONSCREEN,0,0);
  int iLineCount = (int)SendMessage(hwnd,SCI_GETLINECOUNT,0,0);
  int iLast, iTo, iCaretLine;

  if (iLines < 10)
    iLines = 10;   // window not laid out yet
  iLast = iFirst + iLines + iLines / 2;
  if (iLast >= iLineCount)
    iLast = iLineCount - 1;
  if (iLast < 0)
    iLast = 0;

  iTo = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,iLast,0);

  // Brace matching reads the style at the caret, so never leave it behind.
  iCaretLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,iCaret,0);
  if (iCaretLine > iLast) {
    int iCaretEnd = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,iCaretLine,0);
    if (iCaretEnd > iTo)
      iTo = iCaretEnd;
  }
  return iTo;
}

// Called from SCN_UPDATEUI. Small documents keep the old "colourise to EOF"
// behaviour; large ones only extend the styled range into the visible window.
void EditEnsureStyledView(HWND hwnd)
{
  int iLength = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  int iEndStyled = (int)SendMessage(hwnd,SCI_GETENDSTYLED,0,0);
  int iFrom, iTo;

  /* P3: plain text mode has no lexer; writing default styles would only move
     the style buffer's gap inside a multi-GB document. */
  if (bPlainTextMode)
    return;

  if (iLength <= 0 || iEndStyled >= iLength)
    return;

  if (!EditIsLargeDocument(iLength)) {
    iFrom = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,
              SendMessage(hwnd,SCI_LINEFROMPOSITION,iEndStyled,0),0);
    SendMessage(hwnd,SCI_COLOURISE,iFrom,(LPARAM)-1);
    return;
  }

  iFrom = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,
            SendMessage(hwnd,SCI_LINEFROMPOSITION,iEndStyled,0),0);
  iTo = EditStyledViewEnd(hwnd,(int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0));
  if (iTo > iLength)
    iTo = iLength;
  if (iTo <= iEndStyled)
    return;

  SendMessage(hwnd,SCI_COLOURISE,iFrom,iTo);
}

// Called after a lexer change (including the one during file load). Small
// documents are styled completely; large ones only up to the visible window,
// so opening a big file does not lex the whole thing up front.
void EditColouriseDocument(HWND hwnd)
{
  int iLength = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  int iTo;

  /* P3: no lexer in plain text mode, so there is nothing to colourise. */
  if (bPlainTextMode)
    return;

  if (iLength <= 0)
    return;

  if (!EditIsLargeDocument(iLength)) {
    SendMessage(hwnd,SCI_COLOURISE,0,(LPARAM)-1);
    return;
  }

  iTo = EditStyledViewEnd(hwnd,(int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0));
  if (iTo > iLength)
    iTo = iLength;
  if (iTo <= 0)
    iTo = min(iLength,100);
  SendMessage(hwnd,SCI_COLOURISE,0,iTo);
}

static BOOL EditLoadSetText(HWND hwnd,const char *pchText,SIZE_T cbText,BOOL *pbDocTouched)
{
  if (LG_DocTooLarge((ULONGLONG)cbText)) {
    WCHAR wchSize[32];
    LG_FormatSize((ULONGLONG)cbText,wchSize,COUNTOF(wchSize));
    MsgBox(MBWARN,IDS_ERR_DOC_TOOLARGE,wchSize);
    return FALSE;
  }

  *pbDocTouched = TRUE;
  EditSetNewText(hwnd,(char*)pchText,(DWORD)cbText);

  if ((ULONGLONG)SendMessage(hwnd,SCI_GETLENGTH,0,0) != (ULONGLONG)cbText) {
    EditSetNewText(hwnd,"",0);
    MsgBox(MBWARN,IDS_ERR_FILE_READBACK);
    return FALSE;
  }

  return TRUE;
}

// Decides the encoding before the legacy Notepad2 path runs. Either loads the
// text itself (UTF-32), or steers the legacy path by setting iSrcEncoding.
// lpData is freed only when SMART_LOADED is returned.
static int EditSmartDetect(HWND hwnd,LPCWSTR pszFile,char *lpData,SIZE_T *pcbData,
                           BOOL bSkip,int *iEncoding,int *iEOLMode,BOOL *pbDocTouched)
{
  ENC_RESULT r;
  int iEnc = -1;

  if (iSrcEncoding != -1 && (mEncoding[iSrcEncoding].uFlags & NCP_UTF32)) {
    // explicit UTF-32 (recode / command line)
    iEnc = iSrcEncoding;
    ZeroMemory(&r,sizeof(r));
    r.kind = (mEncoding[iEnc].uFlags & NCP_UTF32_BE) ? ENC_KIND_UTF32BE : ENC_KIND_UTF32LE;
    {
      const BYTE *b = (const BYTE *)lpData;
      if (*pcbData >= 4 &&
          ((r.kind == ENC_KIND_UTF32LE && b[0] == 0xFF && b[1] == 0xFE && b[2] == 0 && b[3] == 0) ||
           (r.kind == ENC_KIND_UTF32BE && b[0] == 0 && b[1] == 0 && b[2] == 0xFE && b[3] == 0xFF)))
        r.hasBom = TRUE, r.bomLen = 4;
    }
  }
  else {
    if (bSkip || !bSmartEncodingDetect || iSrcEncoding != -1 || iWeakSrcEncoding != -1)
      return SMART_FALLBACK;
    Enc_Detect((const BYTE *)lpData,*pcbData,&r);
  }

  switch (r.kind) {
    case ENC_KIND_BINARY:
      return (InfoBox(MBYESNO,L"MsgBinaryFile",IDS_WARN_BINARYFILE,PathFindFileName(pszFile)) == IDYES)
               ? SMART_FALLBACK : SMART_CANCEL;

    case ENC_KIND_UTF32LE:
    case ENC_KIND_UTF32BE: {
      BOOL bBE = (r.kind == ENC_KIND_UTF32BE);
      SIZE_T cb = 0;
      char *p;
      int iUtf32Reason = 0;
      SIZE_T cbPayload = *pcbData - r.bomLen;

      if (LG_IncompleteTail(cbPayload,4) != 0) {
        InfoBox(MBWARN,L"MsgFileIncomplete",IDS_ERR_FILE_INCOMPLETE,LG_IncompleteTail(cbPayload,4));
        return SMART_CANCEL;
      }

      p = Utf32ToUtf8((const BYTE *)lpData + r.bomLen,cbPayload,bBE,&cb,&iUtf32Reason);
      if (!p) {
        if (iUtf32Reason == 2) {
          WCHAR wchSize[32];
          LG_FormatSize((ULONGLONG)cbPayload,wchSize,COUNTOF(wchSize));
          MsgBox(MBWARN,IDS_ERR_DOC_TOOLARGE,wchSize);
          return SMART_CANCEL;
        }
        if (iUtf32Reason == 1) {
          MsgBox(MBWARN,IDS_ERR_LOAD_MEMORY);
          return SMART_CANCEL;
        }
        return SMART_FALLBACK;
      }
      if (iEnc < 0)
        iEnc = Encoding_FindUtf32(bBE,r.hasBom);
      SendMessage(hwnd,SCI_SETCODEPAGE,SC_CP_UTF8,0);
      FileVars_Init(p,cb,&fvCurFile);
      if (!EditLoadSetText(hwnd,p,cb,pbDocTouched)) {
        GlobalFree(p);
        return SMART_CANCEL;   // caller still owns lpData
      }
      *iEOLMode = EditDetectEOLMode(hwnd,p,cb);
      *iEncoding = iEnc;
      GlobalFree(p);
      GlobalFree(lpData);
      return SMART_LOADED;
    }

    case ENC_KIND_UTF8:
      // Valid UTF-8 (no BOM) beats a stale "coding: gbk" tag in plain-text files.
      if (!r.hasBom && !r.pureAscii && FileHasEncodingTag(lpData,*pcbData) &&
          !Enc_ExtensionHonorsTags(PathFindExtension(pszFile)))
        iSrcEncoding = CPI_UTF8;
      return SMART_FALLBACK;

    case ENC_KIND_CODEPAGE:
      if (FileHasEncodingTag(lpData,*pcbData) && Enc_ExtensionHonorsTags(PathFindExtension(pszFile)))
        return SMART_FALLBACK;
      if (r.codePage == (UINT)GetACP() && (mEncoding[iDefaultEncoding].uFlags & NCP_DEFAULT))
        iSrcEncoding = CPI_DEFAULT;
      else if ((iEnc = Encoding_FindCodePage(r.codePage)) >= 0)
        iSrcEncoding = iEnc;
      else
        return SMART_FALLBACK;
      iEncDetectConfidence = r.confidence;
      return SMART_FALLBACK;

    default:
      /* Scintilla cannot hold >= 2 GiB of text. For sources above INT_MAX
         bytes only UTF-16/UTF-32 can still fit, and the legacy int-based
         detection cannot inspect them: steer by the sampled verdict. */
      if (*pcbData > (SIZE_T)INT_MAX) {
        if (r.kind == ENC_KIND_UTF16LE) {
          iSrcEncoding = CPI_UNICODE;
          return SMART_FALLBACK;
        }
        if (r.kind == ENC_KIND_UTF16BE) {
          iSrcEncoding = CPI_UNICODEBE;
          return SMART_FALLBACK;
        }
      }
      return SMART_FALLBACK;   // UTF-16 and BOM files: the legacy path handles them
  }
}


static void EditReportDocTooLarge(ULONGLONG cbDoc)
{
  WCHAR wchSize[32];
  LG_FormatSize(cbDoc,wchSize,COUNTOF(wchSize));
  MsgBox(MBWARN,IDS_ERR_DOC_TOOLARGE,wchSize);
}

/* _swab takes an int, so swap in bounded chunks (UTF-16 BE -> LE). */
static void EditSwapBytes16(char *p,SIZE_T cb)
{
  while (cb >= (SIZE_T)(1 << 30)) {
    _swab(p,p,1 << 30);
    p += (1 << 30);
    cb -= (SIZE_T)(1 << 30);
  }
  if (cb > 1)
    _swab(p,p,(int)cb);
}

//=============================================================================
//
//  EditLoadFile()
//
BOOL EditLoadFile(
       HWND hwnd,
       LPCWSTR pszFile,
       BOOL bSkipEncodingDetection,
       int* iEncoding,
       int* iEOLMode,
       BOOL *pbUnicodeErr,
       BOOL *pbFileTooBig,
       BOOL *pbDocTouched,
       BOOL *pbPlainText)
{

  HANDLE hFile;
  LARGE_INTEGER liFileSize;

  ULONGLONG ullFileSize;
  SIZE_T    cbBufSize;
  DWORD  dwFileSizeLimit;
  BOOL   bReadSuccess;
  BOOL   bPlain;

  char* lpData;
  SIZE_T cbData;
  //char  *cp;
  int _iDefaultEncoding;

  BOOL bBOM;
  BOOL bReverse = FALSE;

  *pbUnicodeErr = FALSE;
  *pbFileTooBig = FALSE;
  *pbDocTouched = FALSE;
  *pbPlainText = FALSE;

  hFile = CreateFile(pszFile,
                     GENERIC_READ,
                     FILE_SHARE_READ|FILE_SHARE_WRITE,
                     NULL,
                     OPEN_EXISTING,
                     FILE_ATTRIBUTE_NORMAL,
                     NULL);
  dwLastIOError = GetLastError();

  if (hFile == INVALID_HANDLE_VALUE) {
    iSrcEncoding = -1;
    iWeakSrcEncoding = -1;
    return FALSE;
  }

  // 64-bit size. GetFileSize() would only return the low DWORD and silently
  // truncate anything above 4 GB (or produce an empty doc between 2 and 4 GB).
  if (!GetFileInformationByHandle(hFile,&boundDoc->baseline) ||
      !GetFileSizeEx(hFile,&liFileSize) || liFileSize.QuadPart < 0) {
    CloseHandle(hFile);
    iSrcEncoding = -1;
    iWeakSrcEncoding = -1;
    return FALSE;
  }
  ullFileSize = (ULONGLONG)liFileSize.QuadPart;

  /* > 1 GiB is not a hard limit: ask, then open in plain text mode. */
  bPlain = LG_NeedsPlainText(ullFileSize);
  if (bPlain) {
    WCHAR wchSize[32];
    LG_FormatSize(ullFileSize,wchSize,COUNTOF(wchSize));
    if (InfoBox(MBYESNO,L"MsgPlainTextAsk",IDS_PLAINTEXT_ASK,wchSize) != IDYES) {
      CloseHandle(hFile);
      *pbFileTooBig = TRUE;
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }
    *pbPlainText = TRUE;
  }
  else {
    // Check if a warning message should be displayed for large files
    dwFileSizeLimit = IniGetInt(L"Settings2",L"FileLoadWarningMB",1);
    if (dwFileSizeLimit > 4096)
      dwFileSizeLimit = 4096;
    if (dwFileSizeLimit != 0 && (ULONGLONG)dwFileSizeLimit * 1024 * 1024 < ullFileSize) {
      if (InfoBox(MBYESNO,L"MsgFileSizeWarning",IDS_WARNLOADBIGFILE) != IDYES) {
        CloseHandle(hFile);
        *pbFileTooBig = TRUE;
        iSrcEncoding = -1;
        iWeakSrcEncoding = -1;
        return FALSE;
      }
    }
  }

  if (ullFileSize > (ULONGLONG)(SIZE_T)-1 - 16) {
    CloseHandle(hFile);
    *pbFileTooBig = TRUE;
    MsgBox(MBWARN,IDS_ERR_LOAD_MEMORY);
    iSrcEncoding = -1;
    iWeakSrcEncoding = -1;
    return FALSE;
  }
  cbBufSize = (SIZE_T)ullFileSize + 16;

  lpData = GlobalAlloc(GPTR,cbBufSize);
  if (lpData == NULL) {
    CloseHandle(hFile);
    *pbFileTooBig = TRUE;
    MsgBox(MBWARN,IDS_ERR_LOAD_MEMORY);
    iSrcEncoding = -1;
    iWeakSrcEncoding = -1;
    return FALSE;
  }

  cbData = 0;
  bReadSuccess = TRUE;
  while ((ULONGLONG)cbData < ullFileSize) {
    DWORD cbWant = (DWORD)min((ULONGLONG)0x10000000,ullFileSize - (ULONGLONG)cbData);
    DWORD cbGot = 0;
    if (!ReadFile(hFile,lpData + cbData,cbWant,&cbGot,NULL) || cbGot == 0) {
      bReadSuccess = FALSE;
      break;
    }
    cbData += cbGot;
  }
  bReadSuccess = bReadSuccess && GetFileInformationByHandle(hFile,&boundDoc->observed) &&
    DiskEqual(&boundDoc->baseline,&boundDoc->observed);
  dwLastIOError = GetLastError();
  CloseHandle(hFile);

  if (!bReadSuccess || (ULONGLONG)cbData != ullFileSize) {
    GlobalFree(lpData);
    iSrcEncoding = -1;
    iWeakSrcEncoding = -1;
    return FALSE;
  }

  if (!Encoding_IsValid(iDefaultEncoding))
    iDefaultEncoding = CPI_DEFAULT;

  iEncDetectConfidence = 100;
  if (cbData > 0) {
    int r = EditSmartDetect(hwnd,pszFile,lpData,&cbData,bSkipEncodingDetection,iEncoding,iEOLMode,pbDocTouched);
    if (r == SMART_LOADED) {
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return TRUE;
    }
    if (r == SMART_CANCEL) {
      GlobalFree(lpData);
      *pbFileTooBig = TRUE;   // suppresses the generic load-error box
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }
  }

  /* Scintilla stores positions in int. A source above INT_MAX bytes can only
     fit if it is UTF-16/UTF-32; the legacy int-based heuristics cannot even
     inspect such a buffer, so refuse with the technical reason. */
  if (cbData > (SIZE_T)INT_MAX &&
      iSrcEncoding != CPI_UNICODE && iSrcEncoding != CPI_UNICODEBE) {
    GlobalFree(lpData);
    *pbFileTooBig = TRUE;
    EditReportDocTooLarge((ULONGLONG)cbData);
    iSrcEncoding = -1;
    iWeakSrcEncoding = -1;
    return FALSE;
  }

  _iDefaultEncoding = iDefaultEncoding;
  if (iWeakSrcEncoding != -1 && Encoding_IsValid(iWeakSrcEncoding))
    _iDefaultEncoding = iWeakSrcEncoding;

  *iEncoding = CPI_DEFAULT;

  if (cbData == 0) {
    FileVars_Init(NULL,0,&fvCurFile);
    *iEOLMode = iLineEndings[iDefaultEOLMode];
    if (iSrcEncoding == -1) {
      if (bLoadASCIIasUTF8)
        *iEncoding = CPI_UTF8;
      else
        *iEncoding = _iDefaultEncoding;
    }
    else
      *iEncoding = iSrcEncoding;
    SendMessage(hwnd,SCI_SETCODEPAGE,(mEncoding[*iEncoding].uFlags & NCP_DEFAULT) ? iDefaultCodePage : SC_CP_UTF8,0);
    if (!EditLoadSetText(hwnd,"",0,pbDocTouched)) {
      GlobalFree(lpData);
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }
    SendMessage(hwnd,SCI_SETEOLMODE,iLineEndings[iDefaultEOLMode],0);
    GlobalFree(lpData);
  }

  else if (!bSkipEncodingDetection && (iSrcEncoding == -1 || iSrcEncoding == CPI_UNICODE || iSrcEncoding == CPI_UNICODEBE) &&
      (iSrcEncoding == CPI_UNICODE || iSrcEncoding == CPI_UNICODEBE || IsUnicode(lpData,cbData,&bBOM,&bReverse)) &&
      (iSrcEncoding == CPI_UNICODE || iSrcEncoding == CPI_UNICODEBE || !IsUTF8Signature(lpData))) // check for UTF-8 signature
  {
    char* lpDataUTF8;
    LPWSTR lpSrc;
    int cchSrc, cbUtf8;

    if (iSrcEncoding == CPI_UNICODE) {
      bBOM = (*((UNALIGNED PWCHAR)lpData) == 0xFEFF);
      bReverse = FALSE;
    }
    else if (iSrcEncoding == CPI_UNICODEBE)
      bBOM = (*((UNALIGNED PWCHAR)lpData) == 0xFFFE);

    if (LG_IncompleteTail(cbData,2) != 0) {
      GlobalFree(lpData);
      *pbFileTooBig = TRUE;
      InfoBox(MBWARN,L"MsgFileIncomplete",IDS_ERR_FILE_INCOMPLETE,LG_IncompleteTail(cbData,2));
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }

    if (iSrcEncoding == CPI_UNICODEBE || bReverse) {
      EditSwapBytes16(lpData,cbData);
      if (bBOM)
        *iEncoding = CPI_UNICODEBEBOM;
      else
        *iEncoding = CPI_UNICODEBE;
    }
    else {
      if (bBOM)
        *iEncoding = CPI_UNICODEBOM;
      else
        *iEncoding = CPI_UNICODE;
    }

    lpSrc  = (bBOM) ? (LPWSTR)lpData + 1 : (LPWSTR)lpData;
    {
      SIZE_T cchTotal = cbData / sizeof(WCHAR);
      SIZE_T cchUse;
      if (bBOM) {
        if (cchTotal == 0) {
          GlobalFree(lpData);
          *pbFileTooBig = TRUE;
          MsgBox(MBWARN,IDS_ERR_FILE_READBACK);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        cchTotal--;
      }
      cchUse = cchTotal;
      cchSrc = (cchUse > (SIZE_T)INT_MAX) ? -1 : (int)cchUse;
    }
    if (cchSrc < 0) {
      GlobalFree(lpData);
      *pbFileTooBig = TRUE;
      EditReportDocTooLarge((ULONGLONG)cbData);
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }

    cbUtf8 = WideCharToMultiByte(CP_UTF8,0,lpSrc,cchSrc,NULL,0,NULL,NULL);
    if (cbUtf8 <= 0 || LG_DocTooLarge((ULONGLONG)cbUtf8)) {
      GlobalFree(lpData);
      *pbFileTooBig = TRUE;
      if (cbUtf8 > 0)
        EditReportDocTooLarge((ULONGLONG)cbUtf8);
      else
        MsgBox(MBWARN,IDS_ERR_FILE_READBACK);
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }

    lpDataUTF8 = GlobalAlloc(GPTR,(SIZE_T)cbUtf8 + 1);
    if (lpDataUTF8 == NULL) {
      GlobalFree(lpData);
      *pbFileTooBig = TRUE;
      MsgBox(MBWARN,IDS_ERR_LOAD_MEMORY);
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }
    if (WideCharToMultiByte(CP_UTF8,0,lpSrc,cchSrc,lpDataUTF8,cbUtf8,NULL,NULL) != cbUtf8) {
      GlobalFree(lpDataUTF8);
      GlobalFree(lpData);
      *pbFileTooBig = TRUE;
      MsgBox(MBWARN,IDS_ERR_FILE_READBACK);
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }
    cbData = (SIZE_T)cbUtf8;

    GlobalFree(lpData);
    SendMessage(hwnd,SCI_SETCODEPAGE,SC_CP_UTF8,0);
    FileVars_Init(lpDataUTF8,cbData,&fvCurFile);
    if (!EditLoadSetText(hwnd,lpDataUTF8,(SIZE_T)cbData,pbDocTouched)) {
      GlobalFree(lpDataUTF8);
      iSrcEncoding = -1;
      iWeakSrcEncoding = -1;
      return FALSE;
    }
    *iEOLMode = EditDetectEOLMode(hwnd,lpDataUTF8,cbData);
    GlobalFree(lpDataUTF8);
  }

  else {
    FileVars_Init(lpData,cbData,&fvCurFile);
    if (!bSkipEncodingDetection && (iSrcEncoding == -1 || iSrcEncoding == CPI_UTF8 || iSrcEncoding == CPI_UTF8SIGN) &&
            ((IsUTF8Signature(lpData) ||
              FileVars_IsUTF8(&fvCurFile) ||
              (iSrcEncoding == CPI_UTF8 || iSrcEncoding == CPI_UTF8SIGN) ||
              (IsUTF8(lpData,(int)cbData) &&
              (((UTF8_mbslen_bytes(UTF8StringStart(lpData)) - 1 !=
                UTF8_mbslen(UTF8StringStart(lpData),IsUTF8Signature(lpData) ? (int)(cbData-3) : (int)cbData)) ||
                mEncoding[_iDefaultEncoding].uFlags & NCP_UTF8 ||
                bLoadASCIIasUTF8))))) && !(FileVars_IsNonUTF8(&fvCurFile) &&
                  (iSrcEncoding != CPI_UTF8 && iSrcEncoding != CPI_UTF8SIGN)))
    {
      SendMessage(hwnd,SCI_SETCODEPAGE,SC_CP_UTF8,0);
      if (IsUTF8Signature(lpData)) {
        if (!EditLoadSetText(hwnd,UTF8StringStart(lpData),(SIZE_T)(cbData-3),pbDocTouched)) {
          GlobalFree(lpData);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        *iEncoding = CPI_UTF8SIGN;
        *iEOLMode = EditDetectEOLMode(hwnd,UTF8StringStart(lpData),cbData-3);
      }
      else {
        if (!EditLoadSetText(hwnd,lpData,(SIZE_T)cbData,pbDocTouched)) {
          GlobalFree(lpData);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        *iEncoding = CPI_UTF8;
        *iEOLMode = EditDetectEOLMode(hwnd,lpData,cbData);
      }
      GlobalFree(lpData);
    }

    else {

      UINT uCodePage = CP_UTF8;
      LPWSTR lpDataWide;
      char *lpUtf8;
      int cchWide, cbUtf8;

      if (iSrcEncoding != -1)
        *iEncoding = iSrcEncoding;
      else {
        *iEncoding = FileVars_GetEncoding(&fvCurFile);
        if (*iEncoding == -1) {
          if (fvCurFile.mask & FV_ENCODING)
            *iEncoding = CPI_DEFAULT;
          else {
            if (iWeakSrcEncoding == -1)
              *iEncoding = _iDefaultEncoding;
            else if (mEncoding[iWeakSrcEncoding].uFlags & NCP_INTERNAL)
              *iEncoding = iDefaultEncoding;
            else
              *iEncoding = _iDefaultEncoding;
          }
        }
      }

      if ((mEncoding[*iEncoding].uFlags & NCP_8BIT && mEncoding[*iEncoding].uCodePage != CP_UTF7) ||
          (mEncoding[*iEncoding].uCodePage == CP_UTF7 && IsUTF7(lpData,(int)cbData))) {

        uCodePage  = mEncoding[*iEncoding].uCodePage;

        cchWide = MultiByteToWideChar(uCodePage,0,lpData,(int)cbData,NULL,0);
        if (cchWide <= 0) {
          GlobalFree(lpData);
          *pbFileTooBig = TRUE;
          EditReportDocTooLarge((ULONGLONG)cbData);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }

        lpDataWide = GlobalAlloc(GPTR,(SIZE_T)cchWide * sizeof(WCHAR) + 2);
        if (lpDataWide == NULL) {
          GlobalFree(lpData);
          *pbFileTooBig = TRUE;
          MsgBox(MBWARN,IDS_ERR_LOAD_MEMORY);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        if (MultiByteToWideChar(uCodePage,0,lpData,(int)cbData,lpDataWide,cchWide) != cchWide) {
          GlobalFree(lpDataWide);
          GlobalFree(lpData);
          *pbFileTooBig = TRUE;
          MsgBox(MBWARN,IDS_ERR_FILE_READBACK);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        GlobalFree(lpData);

        cbUtf8 = WideCharToMultiByte(CP_UTF8,0,lpDataWide,cchWide,NULL,0,NULL,NULL);
        if (cbUtf8 <= 0 || LG_DocTooLarge((ULONGLONG)cbUtf8)) {
          GlobalFree(lpDataWide);
          *pbFileTooBig = TRUE;
          if (cbUtf8 > 0)
            EditReportDocTooLarge((ULONGLONG)cbUtf8);
          else
            MsgBox(MBWARN,IDS_ERR_FILE_READBACK);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }

        lpUtf8 = GlobalAlloc(GPTR,(SIZE_T)cbUtf8 + 1);
        if (lpUtf8 == NULL) {
          GlobalFree(lpDataWide);
          *pbFileTooBig = TRUE;
          MsgBox(MBWARN,IDS_ERR_LOAD_MEMORY);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        if (WideCharToMultiByte(CP_UTF8,0,lpDataWide,cchWide,lpUtf8,cbUtf8,NULL,NULL) != cbUtf8) {
          GlobalFree(lpUtf8);
          GlobalFree(lpDataWide);
          *pbFileTooBig = TRUE;
          MsgBox(MBWARN,IDS_ERR_FILE_READBACK);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        GlobalFree(lpDataWide);

        SendMessage(hwnd,SCI_SETCODEPAGE,SC_CP_UTF8,0);
        if (!EditLoadSetText(hwnd,lpUtf8,(SIZE_T)cbUtf8,pbDocTouched)) {
          GlobalFree(lpUtf8);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        *iEOLMode = EditDetectEOLMode(hwnd,lpUtf8,cbUtf8);

        GlobalFree(lpUtf8);
      }

      else {

        SendMessage(hwnd,SCI_SETCODEPAGE,iDefaultCodePage,0);
        if (!EditLoadSetText(hwnd,lpData,(SIZE_T)cbData,pbDocTouched)) {
          GlobalFree(lpData);
          iSrcEncoding = -1;
          iWeakSrcEncoding = -1;
          return FALSE;
        }
        *iEncoding = CPI_DEFAULT;
        *iEOLMode = EditDetectEOLMode(hwnd,lpData,cbData);
        GlobalFree(lpData);
      }
    }
  }

  iSrcEncoding = -1;
  iWeakSrcEncoding = -1;
  return TRUE;

}


// Lists up to 12 distinct characters that uCodePage cannot represent, plus the
// total count and the line of the first one. Scans at most 2M UTF-16 units.
void Encoding_ListLostChars(HWND hwnd,UINT uCodePage,LPWSTR pszOut,int cchOut)
{
  /* The list is capped at 2M UTF-16 units, so only a bounded prefix needs to
     be converted. This keeps a huge document from allocating (and overflowing)
     another full-size buffer just to build a warning string. */
  int cbDoc = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  SIZE_T cb = min((SIZE_T)cbDoc,(SIZE_T)(16 * 1024 * 1024));
  char *p = GlobalAlloc(GPTR,cb + 1);
  LPWSTR w;
  int cch, i, nLost = 0, nShown = 0, iFirst = -1;
  WCHAR wchShown[12][3];
  WCHAR wchFmt[96], wchTail[128];

  *pszOut = 0;
  if (!p)
    return;
  SendMessage(hwnd,SCI_GETTEXT,(WPARAM)(cb + 1),(LPARAM)p);
  w = GlobalAlloc(GPTR,(cb + 1) * sizeof(WCHAR));
  cch = w ? MultiByteToWideChar(CP_UTF8,0,p,(int)cb,w,(int)(cb + 1)) : 0;
  if (cch > 2 * 1024 * 1024)
    cch = 2 * 1024 * 1024;

  for (i = 0; i < cch; i++) {
    int n = (IS_HIGH_SURROGATE(w[i]) && i + 1 < cch && IS_LOW_SURROGATE(w[i+1])) ? 2 : 1;
    BOOL bUsed = FALSE;
    char out[16];
    if (w[i] >= 0x80 || uCodePage == 37 || uCodePage == 500 || uCodePage == 875 || uCodePage == 1026) {
      WideCharToMultiByte(uCodePage,WC_NO_BEST_FIT_CHARS,w + i,n,out,sizeof(out),NULL,&bUsed);
      if (bUsed) {
        int k, dup = 0;
        if (iFirst < 0)
          iFirst = i;
        nLost++;
        for (k = 0; k < nShown; k++)
          if (wchShown[k][0] == w[i] && (n == 1 || wchShown[k][1] == w[i+1]))
            dup = 1;
        if (!dup && nShown < 12) {
          wchShown[nShown][0] = w[i];
          wchShown[nShown][1] = (n == 2) ? w[i+1] : 0;
          wchShown[nShown][2] = 0;
          nShown++;
        }
      }
    }
    i += n - 1;
  }

  for (i = 0; i < nShown; i++) {
    if (i)
      StrCatN(pszOut,L"  ",cchOut);
    StrCatN(pszOut,wchShown[i],cchOut);
  }
  if (nLost > 0) {
    int iLine;
    int iBytePos = WideCharToMultiByte(CP_UTF8,0,w,iFirst,NULL,0,NULL,NULL);
    iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,iBytePos,0) + 1;
    GetString(IDS_ERR_DATALOSS_COUNT,wchFmt,COUNTOF(wchFmt));
    wsprintf(wchTail,wchFmt,nLost,iLine);
    StrCatN(pszOut,wchTail,cchOut);
  }
  if (w)
    GlobalFree(w);
  GlobalFree(p);
}


/* WriteFile takes a DWORD; loop so a save is not limited to 4 GB per call. */
static BOOL EditWriteAll(HANDLE hFile,const void *p,SIZE_T cb)
{
  const BYTE *b = (const BYTE *)p;
  while (cb > 0) {
    DWORD chunk = (DWORD)min(cb,(SIZE_T)(256 * 1024 * 1024));
    DWORD written = 0;
    if (!WriteFile(hFile,b,chunk,&written,NULL) || written != chunk)
      return FALSE;
    b += chunk;
    cb -= chunk;
  }
  return TRUE;
}

//=============================================================================
//
//  EditSaveFile()
//
static BOOL WriteEncoded(HWND hwnd,DOCWRITE *output,int iEncoding,BOOL *pbCancelDataLoss,SIZE_T *resultSize)
{
  HANDLE hFile = output->file;
  BOOL   bWriteSuccess;

  char* lpData;
  SIZE_T cbData;

  // get text
  cbData = (SIZE_T)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  lpData = GlobalAlloc(GPTR,cbData + 1);
  if (!lpData) {
    CloseHandle(hFile);
    MsgBox(MBWARN,IDS_ERR_SAVE_MEMORY);
    return FALSE;
  }
  if (SendMessage(hwnd,SCI_GETTEXT,(WPARAM)(cbData + 1),(LPARAM)lpData) != cbData) {
    GlobalFree(lpData);
    CloseHandle(hFile);
    dwLastIOError = ERROR_READ_FAULT;
    return FALSE;
  }

  if (bAutoStripBlanks || bFixLineEndings) {
    char *clean = GlobalAlloc(GPTR,cbData * 2 + 1);
    if (!clean) {
      GlobalFree(lpData);
      CloseHandle(hFile);
      return FALSE;
    }
    SIZE_T used = 0;
    int mode = SendMessage(hwnd,SCI_GETEOLMODE,0,0);
    for (SIZE_T pos = 0; pos <= cbData; ++pos) {
      if (pos < cbData && lpData[pos] != '\r' && lpData[pos] != '\n') {
        clean[used++] = lpData[pos];
        continue;
      }
      if (bAutoStripBlanks)
        while (used && (clean[used-1] == ' ' || clean[used-1] == '\t')) --used;
      if (pos == cbData) break;
      if (!bFixLineEndings) {
        clean[used++] = lpData[pos];
        continue;
      }
      if (lpData[pos] == '\r' && lpData[pos+1] == '\n') ++pos;
      if (mode != SC_EOL_LF) clean[used++] = '\r';
      if (mode != SC_EOL_CR) clean[used++] = '\n';
    }
    GlobalFree(lpData);
    lpData = clean;
    cbData = used;
    if (LG_DocTooLarge(used)) {
      GlobalFree(clean);
      CloseHandle(hFile);
      MsgBox(MBWARN,IDS_ERR_SAVE_LIMIT);
      return FALSE;
    }
  }
  *resultSize = cbData;

  if (cbData == 0) {
    GlobalFree(lpData);
    BY_HANDLE_FILE_INFORMATION target;
    if (!DiskRead(output->path,&target) || ((target.nFileSizeHigh || target.nFileSizeLow) &&
        MsgBox(MBYESNO,IDS_WARN_SAVEEMPTY) != IDYES)) {
      CloseHandle(hFile);
      *pbCancelDataLoss = TRUE;   // suppress the generic save-error box
      dwLastIOError = ERROR_CANCELLED;
      return FALSE;
    }
    bWriteSuccess = SetEndOfFile(hFile);
    dwLastIOError = GetLastError();
  }

  else {
    if (mEncoding[iEncoding].uFlags & NCP_UTF32)
    {
      BOOL bBE = (mEncoding[iEncoding].uFlags & NCP_UTF32_BE) != 0;
      SIZE_T cbWideAlloc = cbData * 2 + 16;
      LPWSTR lpW;
      int cchW;
      SIZE_T cbOut, o = 0;
      BYTE *out;
      int i;

      lpW = GlobalAlloc(GPTR,cbWideAlloc);
      if (!lpW) {
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_MEMORY);
        return FALSE;
      }
      cchW = MultiByteToWideChar(CP_UTF8,0,lpData,(int)cbData,lpW,(int)(cbWideAlloc / sizeof(WCHAR)));
      if (cchW <= 0) {
        GlobalFree(lpW);
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_LIMIT);
        return FALSE;
      }
      cbOut = (SIZE_T)cchW * 4 + 8;
      if (cbOut < (SIZE_T)cchW) {
        GlobalFree(lpW);
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_LIMIT);
        return FALSE;
      }
      out = GlobalAlloc(GPTR,cbOut);
      if (!out) {
        GlobalFree(lpW);
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_MEMORY);
        return FALSE;
      }

      if (mEncoding[iEncoding].uFlags & NCP_UTF32_BOM) {
        static const BYTE bomLE[4] = { 0xFF,0xFE,0,0 }, bomBE[4] = { 0,0,0xFE,0xFF };
        CopyMemory(out,bBE ? bomBE : bomLE,4);
        o = 4;
      }
      for (i = 0; i < cchW; i++) {
        UINT c = lpW[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < cchW && lpW[i+1] >= 0xDC00 && lpW[i+1] <= 0xDFFF) {
          c = 0x10000 + ((c - 0xD800) << 10) + (lpW[i+1] - 0xDC00);
          i++;
        }
        if (bBE) {
          out[o++] = (BYTE)(c >> 24); out[o++] = (BYTE)(c >> 16);
          out[o++] = (BYTE)(c >> 8);  out[o++] = (BYTE)c;
        }
        else {
          out[o++] = (BYTE)c;         out[o++] = (BYTE)(c >> 8);
          out[o++] = (BYTE)(c >> 16); out[o++] = (BYTE)(c >> 24);
        }
      }

      bWriteSuccess = SetEndOfFile(hFile) && EditWriteAll(hFile,out,o);
      dwLastIOError = GetLastError();
      GlobalFree(out);
      GlobalFree(lpW);
      GlobalFree(lpData);
    }

    else if (mEncoding[iEncoding].uFlags & NCP_UNICODE)
    {
      SIZE_T cbWideAlloc = cbData * 2 + 16;
      LPWSTR lpDataWide;
      int cbDataWide;

      lpDataWide = GlobalAlloc(GPTR,cbWideAlloc);
      if (!lpDataWide) {
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_MEMORY);
        return FALSE;
      }
      cbDataWide = MultiByteToWideChar(CP_UTF8,0,lpData,(int)cbData,lpDataWide,(int)(cbWideAlloc / sizeof(WCHAR)));
      if (cbDataWide <= 0) {
        GlobalFree(lpDataWide);
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_LIMIT);
        return FALSE;
      }

      if (mEncoding[iEncoding].uFlags & NCP_UNICODE_REVERSE)
        EditSwapBytes16((char*)lpDataWide,(SIZE_T)cbDataWide * sizeof(WCHAR));

      bWriteSuccess = SetEndOfFile(hFile);
      if (bWriteSuccess && (mEncoding[iEncoding].uFlags & NCP_UNICODE_BOM)) {
        if (mEncoding[iEncoding].uFlags & NCP_UNICODE_REVERSE)
          bWriteSuccess = EditWriteAll(hFile,"\xFE\xFF",2);
        else
          bWriteSuccess = EditWriteAll(hFile,"\xFF\xFE",2);
      }
      if (bWriteSuccess)
        bWriteSuccess = EditWriteAll(hFile,lpDataWide,(SIZE_T)cbDataWide * sizeof(WCHAR));
      dwLastIOError = GetLastError();

      GlobalFree(lpDataWide);
      GlobalFree(lpData);
    }

    else if (mEncoding[iEncoding].uFlags & NCP_UTF8)
    {
      bWriteSuccess = SetEndOfFile(hFile);
      if (bWriteSuccess && (mEncoding[iEncoding].uFlags & NCP_UTF8_SIGN))
        bWriteSuccess = EditWriteAll(hFile,"\xEF\xBB\xBF",3);
      if (bWriteSuccess)
        bWriteSuccess = EditWriteAll(hFile,lpData,cbData);
      dwLastIOError = GetLastError();

      GlobalFree(lpData);
    }

    else if (mEncoding[iEncoding].uFlags & NCP_8BIT) {

      BOOL bLossy = FALSE, bSwitchUtf8 = FALSE;
      UINT uCodePage = mEncoding[iEncoding].uCodePage;
      SIZE_T cbWideAlloc = cbData * 2 + 16;
      LPWSTR lpDataWide;
      int cbDataWide, cbOut, n;
      BYTE *out;

      lpDataWide = GlobalAlloc(GPTR,cbWideAlloc);
      if (!lpDataWide) {
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_MEMORY);
        return FALSE;
      }
      cbDataWide = MultiByteToWideChar(CP_UTF8,0,lpData,(int)cbData,lpDataWide,(int)(cbWideAlloc / sizeof(WCHAR)));
      if (cbDataWide <= 0) {
        GlobalFree(lpDataWide);
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_LIMIT);
        return FALSE;
      }

      cbOut = WideCharToMultiByte(uCodePage,0,lpDataWide,cbDataWide,NULL,0,NULL,NULL);
      if (cbOut <= 0) {
        GlobalFree(lpDataWide);
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_LIMIT);
        return FALSE;
      }

      out = GlobalAlloc(GPTR,(SIZE_T)cbOut + 1);
      if (!out) {
        GlobalFree(lpDataWide);
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_MEMORY);
        return FALSE;
      }

      n = WideCharToMultiByte(uCodePage,WC_NO_BEST_FIT_CHARS,lpDataWide,cbDataWide,(char*)out,cbOut,NULL,&bLossy);
      if (n == 0) {
        bLossy = FALSE;
        n = WideCharToMultiByte(uCodePage,0,lpDataWide,cbDataWide,(char*)out,cbOut,NULL,NULL);
      }
      else if (bLossy) {
        WCHAR wchLost[256];
        int r;
        Encoding_ListLostChars(hwnd,uCodePage,wchLost,COUNTOF(wchLost));
        Encoding_GetLabel(iEncoding);
        r = MsgBox(MBYESNOCANCEL,IDS_ERR_DATALOSS,mEncoding[iEncoding].wchLabel,wchLost);
        if (r == IDYES)
          bSwitchUtf8 = TRUE;
        else if (r != IDNO) {
          GlobalFree(out);
          GlobalFree(lpDataWide);
          GlobalFree(lpData);
          CloseHandle(hFile);
          *pbCancelDataLoss = TRUE;
          return FALSE;
        }
        else {
          bLossy = FALSE;
          n = WideCharToMultiByte(uCodePage,0,lpDataWide,cbDataWide,(char*)out,cbOut,NULL,NULL);
        }
      }
      GlobalFree(lpDataWide);

      if (n <= 0 && !bSwitchUtf8) {
        GlobalFree(out);
        GlobalFree(lpData);
        CloseHandle(hFile);
        MsgBox(MBWARN,IDS_ERR_SAVE_LIMIT);
        return FALSE;
      }

      if (bSwitchUtf8) {
        GlobalFree(out);
        *pbCancelDataLoss = 2;   // signals "switched to UTF-8"
        bWriteSuccess = SetEndOfFile(hFile) && EditWriteAll(hFile,lpData,cbData);
        GlobalFree(lpData);
      }
      else {
        bWriteSuccess = SetEndOfFile(hFile) && EditWriteAll(hFile,out,(SIZE_T)n);
        GlobalFree(out);
        GlobalFree(lpData);
      }
      dwLastIOError = GetLastError();
    }

    else {
      bWriteSuccess = SetEndOfFile(hFile) && EditWriteAll(hFile,lpData,cbData);
      dwLastIOError = GetLastError();
      GlobalFree(lpData);
    }
  }

  bWriteSuccess = bWriteSuccess && FlushFileBuffers(hFile);
  return CloseHandle(hFile) && bWriteSuccess;
}

BOOL EditSaveFile(HWND hwnd,LPCWSTR pszFile,int encoding,BOOL *decision,BOOL copy)
{
  DOCWRITE output;
  SIZE_T size;
  if (!DocPrepare(&output,pszFile,copy,decision)) return FALSE;
  BOOL ok = WriteEncoded(hwnd,&output,encoding,decision,&size);
  if (!DocFinish(&output,ok,decision)) {
    if (*decision == 2) *decision = FALSE;
    return FALSE;
  }
  if (copy) return TRUE;
  SendMessage(hwnd,SCI_SETSTATUS,SC_STATUS_OK,0);
  if (bFixLineEndings || bAutoStripBlanks) {
    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    if (bFixLineEndings) {
      SendMessage(hwnd,SCI_CONVERTEOLS,SendMessage(hwnd,SCI_GETEOLMODE,0,0),0);
      EditFixPositions(hwnd);
    }
    if (bAutoStripBlanks) EditStripTrailingBlanks(hwnd,TRUE);
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
  }
  if (SendMessage(hwnd,SCI_GETSTATUS,0,0) || SendMessage(hwnd,SCI_GETLENGTH,0,0) != size) {
    boundDoc->converted = TRUE;
    *decision = TRUE;
    MsgBox(MBWARN,IDS_SYNC_FAILED,pszFile);
    return FALSE;
  }
  SendMessage(hwnd,SCI_SETSAVEPOINT,0,0);
  boundDoc->baseline = boundDoc->observed = output.expected;
  boundDoc->pending = boundDoc->deleted = FALSE;
  boundDoc->converted = FALSE;
  return TRUE;
}


//=============================================================================
//
//  EditInvertCase()
//
void EditInvertCase(HWND hwnd)
{
  int cchTextW;
  int iCurPos;
  int iAnchorPos;
  UINT cpEdit;
  int i;
  BOOL bChanged = FALSE;

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos != iAnchorPos)
  {
    if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
    {
      int iSelCount = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0) -
                        (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);

      char*  pszText  = GlobalAlloc(GPTR,(iSelCount)+2);
      LPWSTR pszTextW = GlobalAlloc(GPTR,(iSelCount*2)+2);

      if (pszText == NULL || pszTextW == NULL) {
        GlobalFree(pszText);
        GlobalFree(pszTextW);
        return;
      }

      SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)pszText);

      cpEdit = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);

      cchTextW = MultiByteToWideChar(cpEdit,0,pszText,iSelCount,pszTextW,(int)GlobalSize(pszTextW)/sizeof(WCHAR));

      for (i = 0; i < cchTextW; i++) {
        if (IsCharUpperW(pszTextW[i])) {
          pszTextW[i] = LOWORD(CharLowerW((LPWSTR)(LONG_PTR)MAKELONG(pszTextW[i],0)));
          bChanged = TRUE;
        }
        else if (IsCharLowerW(pszTextW[i])) {
          pszTextW[i] = LOWORD(CharUpperW((LPWSTR)(LONG_PTR)MAKELONG(pszTextW[i],0)));
          bChanged = TRUE;
        }
      }

      if (bChanged) {

        WideCharToMultiByte(cpEdit,0,pszTextW,cchTextW,pszText,(int)GlobalSize(pszText),NULL,NULL);

        SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
        SendMessage(hwnd,SCI_CLEAR,0,0);
        SendMessage(hwnd,SCI_ADDTEXT,(WPARAM)iSelCount,(LPARAM)pszText);
        SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
        SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

      }

      GlobalFree(pszText);
      GlobalFree(pszTextW);
    }
    else
      MsgBox(MBINFO,IDS_SELRECT);
  }
}


//=============================================================================
//
//  EditTitleCase()
//
void EditTitleCase(HWND hwnd)
{
  int cchTextW;
  int iCurPos;
  int iAnchorPos;
  UINT cpEdit;
  int i;
  BOOL bNewWord = TRUE;
  BOOL bWordEnd = TRUE;
  BOOL bChanged = FALSE;

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos != iAnchorPos)
  {
    if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
    {
      int iSelCount = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0) -
                        (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);

      char*  pszText  = GlobalAlloc(GPTR,(iSelCount)+2);
      LPWSTR pszTextW = GlobalAlloc(GPTR,(iSelCount*2)+2);

      if (pszText == NULL || pszTextW == NULL) {
        GlobalFree(pszText);
        GlobalFree(pszTextW);
        return;
      }

      SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)pszText);

      cpEdit = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);

      cchTextW = MultiByteToWideChar(cpEdit,0,pszText,iSelCount,pszTextW,(int)GlobalSize(pszTextW)/sizeof(WCHAR));

      if (IsW7()) {

        LPWSTR pszMappedW = LocalAlloc(LPTR,LocalSize(pszTextW));

        if (LCMapString(
              LOCALE_SYSTEM_DEFAULT,LCMAP_LINGUISTIC_CASING|/*LCMAP_TITLECASE*/0x00000300,
              pszTextW,cchTextW,pszMappedW,(int)LocalSize(pszMappedW)/sizeof(WCHAR))) {

          StrCpyN(pszTextW,pszMappedW,(int)GlobalSize(pszTextW)/sizeof(WCHAR));
          bChanged = TRUE;
        }
        else
          bChanged = FALSE;

        LocalFree(pszMappedW);
      }

      else {

        for (i = 0; i < cchTextW; i++) {
          BOOL bAlphaNumeric = IsCharAlphaNumericW(pszTextW[i]);
          if (!bAlphaNumeric && (!StrChr(L"\x0027\x2019\x0060\x00B4",pszTextW[i]) || bWordEnd)) {
            bNewWord = TRUE;
          }
          else {
            if (bNewWord) {
              if (IsCharLowerW(pszTextW[i])) {
                pszTextW[i] = LOWORD(CharUpperW((LPWSTR)(LONG_PTR)MAKELONG(pszTextW[i],0)));
                bChanged = TRUE;
              }
            }
            else {
              if (IsCharUpperW(pszTextW[i])) {
                pszTextW[i] = LOWORD(CharLowerW((LPWSTR)(LONG_PTR)MAKELONG(pszTextW[i],0)));
                bChanged = TRUE;
              }
            }
            bNewWord = FALSE;
          }
          bWordEnd = !bAlphaNumeric;
        }
      }

      if (bChanged) {

        WideCharToMultiByte(cpEdit,0,pszTextW,cchTextW,pszText,(int)GlobalSize(pszText),NULL,NULL);

        SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
        SendMessage(hwnd,SCI_CLEAR,0,0);
        SendMessage(hwnd,SCI_ADDTEXT,(WPARAM)iSelCount,(LPARAM)pszText);
        SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
        SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

      }

      GlobalFree(pszText);
      GlobalFree(pszTextW);
    }
    else
      MsgBox(MBINFO,IDS_SELRECT);
  }
}


//=============================================================================
//
//  EditSentenceCase()
//
void EditSentenceCase(HWND hwnd)
{
  int cchTextW;
  int iCurPos;
  int iAnchorPos;
  UINT cpEdit;
  int i;
  BOOL bNewSentence = TRUE;
  BOOL bChanged = FALSE;

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos != iAnchorPos)
  {
    if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
    {
      int iSelCount = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0) -
                        (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);

      char*  pszText  = GlobalAlloc(GPTR,(iSelCount)+2);
      LPWSTR pszTextW = GlobalAlloc(GPTR,(iSelCount*2)+2);

      if (pszText == NULL || pszTextW == NULL) {
        GlobalFree(pszText);
        GlobalFree(pszTextW);
        return;
      }

      SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)pszText);

      cpEdit = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);

      cchTextW = MultiByteToWideChar(cpEdit,0,pszText,iSelCount,pszTextW,(int)GlobalSize(pszTextW)/sizeof(WCHAR));

      for (i = 0; i < cchTextW; i++) {
        if (StrChr(L".;!?\r\n",pszTextW[i])) {
          bNewSentence = TRUE;
        }
        else {
          if (IsCharAlphaNumericW(pszTextW[i])) {
            if (bNewSentence) {
              if (IsCharLowerW(pszTextW[i])) {
                pszTextW[i] = LOWORD(CharUpperW((LPWSTR)(LONG_PTR)MAKELONG(pszTextW[i],0)));
                bChanged = TRUE;
              }
              bNewSentence = FALSE;
            }
            else {
              if (IsCharUpperW(pszTextW[i])) {
                pszTextW[i] = LOWORD(CharLowerW((LPWSTR)(LONG_PTR)MAKELONG(pszTextW[i],0)));
                bChanged = TRUE;
              }
            }
          }
        }
      }

      if (bChanged) {

        WideCharToMultiByte(cpEdit,0,pszTextW,cchTextW,pszText,(int)GlobalSize(pszText),NULL,NULL);

        SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
        SendMessage(hwnd,SCI_CLEAR,0,0);
        SendMessage(hwnd,SCI_ADDTEXT,(WPARAM)iSelCount,(LPARAM)pszText);
        SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
        SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
      }

      GlobalFree(pszText);
      GlobalFree(pszTextW);
    }
    else
      MsgBox(MBINFO,IDS_SELRECT);
  }
}


//=============================================================================
//
//  EditURLEncode()
//
void EditURLEncode(HWND hwnd)
{
  TextCmd_Run(hwndMain,hwnd,IDM_EDIT_URLENCODE);
}


//=============================================================================
//
//  EditURLDecode()
//
void EditURLDecode(HWND hwnd)
{
  TextCmd_Run(hwndMain,hwnd,IDM_EDIT_URLDECODE);
}


//=============================================================================
//
//  EditEscapeCChars()
//
void EditEscapeCChars(HWND hwnd) {
  TextCmd_Run(hwndMain,hwnd,IDM_EDIT_ESCAPECCHARS);
}


//=============================================================================
//
//  EditUnescapeCChars()
//
void EditUnescapeCChars(HWND hwnd) {
  TextCmd_Run(hwndMain,hwnd,IDM_EDIT_UNESCAPECCHARS);
}


//=============================================================================
//
//  EditChar2Hex()
//
void EditChar2Hex(HWND hwnd) {

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {

    int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    int iSelEnd = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
    int cbSel = iSelEnd - iSelStart;

    // A single character is at most 4 bytes (UTF-8); a surrogate pair counts as one.
    if (SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0) ==
        SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0) &&
        cbSel > 0 && cbSel <= 4) {

      char  ch[32];
      WCHAR wch[32];
      UINT  cp = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);
      int   cwch;

      SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)ch);

      if (ch[0] == 0 && cbSel == 1)
        lstrcpyA(ch,"\\x00");

      else {
        cwch = MultiByteToWideChar(cp,0,ch,cbSel,wch,COUNTOF(wch));
        if (cwch == 1 && wch[0] <= 0xFF)
          wsprintfA(ch,"\\x%02X",wch[0] & 0xFF);
        else if (cwch == 1)
          wsprintfA(ch,"\\u%04X",wch[0]);
        else if (cwch == 2 && IS_HIGH_SURROGATE(wch[0]) && IS_LOW_SURROGATE(wch[1]))
          wsprintfA(ch,"\\U%08X",0x10000 + (((wch[0] - 0xD800) << 10) | (wch[1] - 0xDC00)));
        else
          return;
      }

      SendMessage(hwnd,SCI_REPLACESEL,0,(LPARAM)ch);
      SendMessage(hwnd,SCI_SETSEL,iSelStart,iSelStart+lstrlenA(ch));
    }
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditHex2Char()
//
void EditHex2Char(HWND hwnd) {

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {

    char ch[32];
    int  i;
    BOOL bTrySelExpand = FALSE;

    int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

    if (iSelEnd - iSelStart) {

      if (SendMessage(hwnd,SCI_GETSELTEXT,0,0) <= COUNTOF(ch)) {

        SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)ch);

        if (StrChrIA(ch,' ') || StrChrIA(ch,'\t') || StrChrIA(ch,'\r') || StrChrIA(ch,'\n') || StrChrIA(ch,'-'))
          return;

        // \u{1F600} -> \u1F600
        if (StrCmpNIA(ch,"\\u{",3) == 0 || StrCmpNIA(ch,"u{",2) == 0) {
          char *pb = StrChrA(ch,'{');
          char *pe = StrChrA(pb,'}');
          if (!pe || pe[1] != 0)
            return;
          *pe = 0;
          MoveMemory(pb,pb+1,lstrlenA(pb+1)+1);
        }

        if (StrCmpNIA(ch,"\\x",2) == 0 || StrCmpNIA(ch,"\\u",2) == 0) {
          ch[0] = '0';
          ch[1] = 'x';
        }

        else if (StrChrIA("xu",ch[0])) {
          ch[0] = '0';
          bTrySelExpand = TRUE;
        }

        if (sscanf(ch,"%x",&i) == 1) {
          int cch;
          if ((unsigned)i > 0x10FFFF || (i >= 0xD800 && i <= 0xDFFF))
            return;
          if (i == 0) {
            ch[0] = 0;
            cch = 1;
          }
          else {
            UINT  cp = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);
            WCHAR wch[4];
            if (i > 0xFFFF) {
              wch[0] = (WCHAR)(0xD800 + ((i - 0x10000) >> 10));
              wch[1] = (WCHAR)(0xDC00 + ((i - 0x10000) & 0x3FF));
              wch[2] = 0;
            }
            else {
              wch[0] = (WCHAR)i;
              wch[1] = 0;
            }
            cch = WideCharToMultiByte(cp,0,wch,-1,ch,COUNTOF(ch),NULL,NULL) - 1;
            if (bTrySelExpand && (char)SendMessage(hwnd,SCI_GETCHARAT,(WPARAM)iSelStart-1,0) == '\\') {
              iSelStart--;
            }
          }
          SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iSelStart,0);
          SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iSelEnd,0);
          SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)cch,(LPARAM)ch);
          SendMessage(hwnd,SCI_SETSEL,iSelStart,iSelStart+cch);
        }
      }
    }
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditModifyNumber()
//
void EditModifyNumber(HWND hwnd,BOOL bIncrease) {

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {

    int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

    if (iSelEnd - iSelStart) {

      char chFormat[32] = "";
      char chNumber[32];
      int  iNumber;
      int  iWidth;

      if (SendMessage(hwnd,SCI_GETSELTEXT,0,0) <= COUNTOF(chNumber)) {
        SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)chNumber);

        if (StrChrIA(chNumber,'-'))
          return;

        if (!StrChrIA(chNumber,'x') && sscanf(chNumber,"%d",&iNumber) == 1) {
          iWidth = lstrlenA(chNumber);
          if (iNumber >= 0) {
            if (bIncrease && iNumber < INT_MAX)
              iNumber++;
            if (!bIncrease && iNumber > 0)
              iNumber--;
            wsprintfA(chFormat,"%%0%ii",iWidth);
            wsprintfA(chNumber,chFormat,iNumber);
            SendMessage(hwnd,SCI_REPLACESEL,0,(LPARAM)chNumber);
            SendMessage(hwnd,SCI_SETSEL,iSelStart,iSelStart+lstrlenA(chNumber));
          }
        }
        else if (sscanf(chNumber,"%x",&iNumber) == 1) {
          int i;
          BOOL bUppercase = FALSE;
          iWidth = lstrlenA(chNumber) - 2;
          if (iNumber >= 0) {
            if (bIncrease && iNumber < INT_MAX)
              iNumber++;
            if (!bIncrease && iNumber > 0)
              iNumber--;
            for (i = lstrlenA(chNumber) -1 ; i >= 0; i--) {
              if (IsCharLowerA(chNumber[i]))
                break;
              else if (IsCharUpper(chNumber[i])) {
                bUppercase = TRUE;
                break;
              }
            }
            if (bUppercase)
              wsprintfA(chFormat,"%%#0%iX",iWidth);
            else
              wsprintfA(chFormat,"%%#0%ix",iWidth);
            wsprintfA(chNumber,chFormat,iNumber);
            SendMessage(hwnd,SCI_REPLACESEL,0,(LPARAM)chNumber);
            SendMessage(hwnd,SCI_SETSEL,iSelStart,iSelStart+lstrlenA(chNumber));
          }
        }
      }
    }
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditTabsToSpaces()
//
void EditTabsToSpaces(HWND hwnd,int nTabWidth,BOOL bOnlyIndentingWS)
{
  char* pszText;
  LPWSTR pszTextW;
  int cchTextW;
  int iTextW;
  LPWSTR pszConvW;
  int cchConvW;
  int cchConvM;
  int i,j;
  int iLine;
  int iCurPos;
  int iAnchorPos;
  int iSelStart;
  int iSelEnd;
  int iSelCount;
  UINT cpEdit;
  struct TextRange tr;
  BOOL bIsLineStart = TRUE;
  BOOL bModified = FALSE;

  if (SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {
    MsgBox(MBINFO,IDS_SELRECT);
    return;
  }

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos == iAnchorPos) /*{
    iSelStart = 0;
    iSelEnd   = SendMessage(hwnd,SCI_GETLENGTH,0,0);
  }*/
    return;

  else {
    iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  }

  iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
  iSelStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);

  iSelCount = iSelEnd - iSelStart;

  pszText = GlobalAlloc(GPTR,(iSelCount)+2);
  if (pszText == NULL)
    return;

  pszTextW = GlobalAlloc(GPTR,(iSelCount*2)+2);
  if (pszTextW == NULL) {
    GlobalFree(pszText);
    return;
  }

  tr.chrg.cpMin = iSelStart;
  tr.chrg.cpMax = iSelEnd;
  tr.lpstrText = pszText;
  SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr);

  cpEdit = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);

  cchTextW = MultiByteToWideChar(cpEdit,0,pszText,iSelCount,pszTextW,(int)GlobalSize(pszTextW)/sizeof(WCHAR));
  GlobalFree(pszText);

  pszConvW = GlobalAlloc(GPTR,cchTextW*sizeof(WCHAR)*nTabWidth+2);
  if (pszConvW == NULL) {
    GlobalFree(pszTextW);
    return;
  }

  cchConvW = 0;

  // Contributed by Homam
  // Thank you very much!
  i=0;
  for (iTextW = 0; iTextW < cchTextW; iTextW++)
  {
    WCHAR w = pszTextW[iTextW];
    if (w == L'\t' && (!bOnlyIndentingWS || bOnlyIndentingWS && bIsLineStart)) {
      for (j = 0; j < nTabWidth - i % nTabWidth; j++)
        pszConvW[cchConvW++] = L' ';
      i = 0;
      bModified = TRUE;
    }
    else {
      i++;
      if (w == L'\n' || w == L'\r') {
        i = 0;
        bIsLineStart = TRUE;
      }
      else if (w != L' ')
        bIsLineStart = FALSE;
      pszConvW[cchConvW++] = w;
    }
  }

  GlobalFree(pszTextW);

  if (bModified) {
    pszText = GlobalAlloc(GPTR,cchConvW * 3);

    cchConvM = WideCharToMultiByte(cpEdit,0,pszConvW,cchConvW,pszText,(int)GlobalSize(pszText),NULL,NULL);
    GlobalFree(pszConvW);

    if (iAnchorPos > iCurPos) {
      iCurPos = iSelStart;
      iAnchorPos = iSelStart + cchConvM;
    }
    else {
      iAnchorPos = iSelStart;
      iCurPos = iSelStart + cchConvM;
    }

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iSelStart,0);
    SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iSelEnd,0);
    SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)cchConvM,(LPARAM)pszText);
    //SendMessage(hwnd,SCI_CLEAR,0,0);
    //SendMessage(hwnd,SCI_ADDTEXT,(WPARAM)cchConvW,(LPARAM)pszText);
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

    GlobalFree(pszText);
  }

  else
    GlobalFree(pszConvW);
}


//=============================================================================
//
//  EditSpacesToTabs()
//
void EditSpacesToTabs(HWND hwnd,int nTabWidth,BOOL bOnlyIndentingWS)
{
  char* pszText;
  LPWSTR pszTextW;
  int cchTextW;
  int iTextW;
  LPWSTR pszConvW;
  int cchConvW;
  int cchConvM;
  int i,j,t;
  int iLine;
  int iCurPos;
  int iAnchorPos;
  int iSelStart;
  int iSelEnd;
  int iSelCount;
  UINT cpEdit;
  struct TextRange tr;
  WCHAR space[256];
  BOOL bIsLineStart = TRUE;
  BOOL bModified = FALSE;

  if (SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {
    MsgBox(MBINFO,IDS_SELRECT);
    return;
  }

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos == iAnchorPos) /*{
    iSelStart = 0;
    iSelEnd   = SendMessage(hwnd,SCI_GETLENGTH,0,0);
  }*/
    return;

  else {
    iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  }

  iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
  iSelStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);

  iSelCount = iSelEnd - iSelStart;

  pszText = GlobalAlloc(GPTR,(iSelCount)+2);
  if (pszText == NULL)
    return;

  pszTextW = GlobalAlloc(GPTR,(iSelCount*2)+2);
  if (pszTextW == NULL) {
    GlobalFree(pszText);
    return;
  }

  tr.chrg.cpMin = iSelStart;
  tr.chrg.cpMax = iSelEnd;
  tr.lpstrText = pszText;
  SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr);

  cpEdit = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);

  cchTextW = MultiByteToWideChar(cpEdit,0,pszText,iSelCount,pszTextW,(int)GlobalSize(pszTextW)/sizeof(WCHAR));
  GlobalFree(pszText);

  pszConvW = GlobalAlloc(GPTR,cchTextW*sizeof(WCHAR)+2);
  if (pszConvW == NULL) {
    GlobalFree(pszTextW);
    return;
  }

  cchConvW = 0;

  // Contributed by Homam
  // Thank you very much!
  i = j = 0;
  for (iTextW = 0; iTextW < cchTextW; iTextW++)
  {
    WCHAR w = pszTextW[iTextW];
    if ((w == L' ' || w == L'\t') && (!bOnlyIndentingWS || bOnlyIndentingWS && bIsLineStart)) {
      space[j++] = w;
      if (j == nTabWidth - i % nTabWidth || w == L'\t') {
        if (j > 1 || pszTextW[iTextW+1] == L' ' || pszTextW[iTextW+1] == L'\t')
          pszConvW[cchConvW++] = L'\t';
        else
          pszConvW[cchConvW++] = w;
        i = j = 0;
        bModified = bModified || (w != pszConvW[cchConvW-1]);
      }
    }
    else {
      i += j + 1;
      if (j > 0) {
        //space[j] = '\0';
        for (t = 0; t < j; t++)
          pszConvW[cchConvW++] = space[t];
        j = 0;
      }
      if (w == L'\n' || w == L'\r') {
        i = 0;
        bIsLineStart = TRUE;
      }
      else
        bIsLineStart = FALSE;
      pszConvW[cchConvW++] = w;
    }
  }
  if (j > 0) {
    for (t = 0; t < j; t++)
      pszConvW[cchConvW++] = space[t];
    }

  GlobalFree(pszTextW);

  if (bModified || cchConvW != cchTextW) {
    pszText = GlobalAlloc(GPTR,cchConvW * 3);

    cchConvM = WideCharToMultiByte(cpEdit,0,pszConvW,cchConvW,pszText,(int)GlobalSize(pszText),NULL,NULL);
    GlobalFree(pszConvW);

    if (iAnchorPos > iCurPos) {
      iCurPos = iSelStart;
      iAnchorPos = iSelStart + cchConvM;
    }
    else {
      iAnchorPos = iSelStart;
      iCurPos = iSelStart + cchConvM;
    }

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iSelStart,0);
    SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iSelEnd,0);
    SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)cchConvM,(LPARAM)pszText);
    //SendMessage(hwnd,SCI_CLEAR,0,0);
    //SendMessage(hwnd,SCI_ADDTEXT,(WPARAM)cchConvW,(LPARAM)pszText);
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

    GlobalFree(pszText);
  }

  else
    GlobalFree(pszConvW);
}


//=============================================================================
//
//  EditMoveUp()
//
void EditMoveUp(HWND hwnd)
{

  int iCurPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
  int iCurLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iCurPos,0);
  int iAnchorLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iAnchorPos,0);

  if (iCurLine == iAnchorLine) {

    int iLineCurPos = iCurPos - (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iCurLine,0);
    int iLineAnchorPos = iAnchorPos - (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iAnchorLine,0);
    if (iCurLine > 0) {

      SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
      SendMessage(hwnd,SCI_LINETRANSPOSE,0,0);
      SendMessage(hwnd,SCI_SETSEL,
        (WPARAM)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iAnchorLine-1,0)+iLineAnchorPos,
        (LPARAM)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iCurLine-1,0)+iLineCurPos);
      SendMessage(hwnd,SCI_CHOOSECARETX,0,0);
      SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    }
  }
  else if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {

    int iLineSrc = min(iCurLine,iAnchorLine) -1;
    if (iLineSrc >= 0) {

      DWORD cLine;
      char *pLine;
      int iLineSrcStart;
      int iLineSrcEnd;
      int iLineDest;
      int iLineDestStart;

      cLine = (int)SendMessage(hwnd,SCI_GETLINE,(WPARAM)iLineSrc,0);
      pLine = LocalAlloc(LPTR,cLine+1);
      SendMessage(hwnd,SCI_GETLINE,(WPARAM)iLineSrc,(LPARAM)pLine);

      iLineSrcStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc,0);
      iLineSrcEnd = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc+1,0);

      iLineDest = max(iCurLine,iAnchorLine);
      if (max(iCurPos,iAnchorPos) <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineDest,0)) {
        if (iLineDest >= 1)
          iLineDest--;
      }

      SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

      SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iLineSrcStart,0);
      SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iLineSrcEnd,0);
      SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");

      iLineDestStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineDest,0);

      SendMessage(hwnd,SCI_INSERTTEXT,(WPARAM)iLineDestStart,(LPARAM)pLine);

      LocalFree(pLine);

      if (iLineDest == SendMessage(hwnd,SCI_GETLINECOUNT,0,0) -1) {

        char chaEOL[] = "\r\n";
        int iEOLMode = (int)SendMessage(hwnd,SCI_GETEOLMODE,0,0);
        if (iEOLMode == SC_EOL_CR)
          chaEOL[1] = 0;
        else if (iEOLMode == SC_EOL_LF) {
          chaEOL[0] = '\n';
          chaEOL[1] = 0;
        }

        SendMessage(hwnd,SCI_INSERTTEXT,(WPARAM)iLineDestStart,(LPARAM)chaEOL);
        SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)
          SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLineDest,0),0);
        SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)
          SendMessage(hwnd,SCI_GETLENGTH,0,0),0);
        SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");
      }

      if (iCurPos < iAnchorPos) {
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iCurLine-1,0);
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineDest,0);
      }
      else {
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iAnchorLine-1,0);
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineDest,0);
      }
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);

      SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    }
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditMoveDown()
//
void EditMoveDown(HWND hwnd)
{

  int iCurPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
  int iCurLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iCurPos,0);
  int iAnchorLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iAnchorPos,0);

  if (iCurLine == iAnchorLine) {

    int iLineCurPos = iCurPos - (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iCurLine,0);
    int iLineAnchorPos = iAnchorPos - (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iAnchorLine,0);
    if (iCurLine < SendMessage(hwnd,SCI_GETLINECOUNT,0,0) - 1) {
      SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
      SendMessage(hwnd,SCI_GOTOLINE,(WPARAM)iCurLine+1,0);
      SendMessage(hwnd,SCI_LINETRANSPOSE,0,0);
      SendMessage(hwnd,SCI_SETSEL,
        (WPARAM)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iAnchorLine+1,0)+iLineAnchorPos,
        (LPARAM)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iCurLine+1,0)+iLineCurPos);
      SendMessage(hwnd,SCI_CHOOSECARETX,0,0);
      SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    }
  }
  else if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {

    int iLineSrc = max(iCurLine,iAnchorLine) +1;
    if (max(iCurPos,iAnchorPos) <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc-1,0)) {
      if (iLineSrc >= 1)
        iLineSrc--;
    }

    if (iLineSrc <= SendMessage(hwnd,SCI_GETLINECOUNT,0,0) -1) {

      DWORD cLine;
      char *pLine;
      int iLineSrcStart;
      int iLineSrcEnd;
      int iLineDest;
      int iLineDestStart;

      BOOL bLastLine = (iLineSrc == SendMessage(hwnd,SCI_GETLINECOUNT,0,0) -1);

      if (bLastLine &&
        (SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLineSrc,0) -
        SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc,0) == 0) &&
        (SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLineSrc-1,0) -
        SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc-1,0) == 0))
        return;

      if (bLastLine) {
        char chaEOL[] = "\r\n";
        int iEOLMode = (int)SendMessage(hwnd,SCI_GETEOLMODE,0,0);
        if (iEOLMode == SC_EOL_CR)
          chaEOL[1] = 0;
        else if (iEOLMode == SC_EOL_LF) {
          chaEOL[0] = '\n';
          chaEOL[1] = 0;
        }
        SendMessage(hwnd,SCI_APPENDTEXT,(WPARAM)lstrlenA(chaEOL),(LPARAM)chaEOL);
      }

      cLine = (int)SendMessage(hwnd,SCI_GETLINE,(WPARAM)iLineSrc,0);
      pLine = LocalAlloc(LPTR,cLine+3);
      SendMessage(hwnd,SCI_GETLINE,(WPARAM)iLineSrc,(LPARAM)pLine);

      iLineSrcStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc,0);
      iLineSrcEnd = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc+1,0);

      iLineDest = min(iCurLine,iAnchorLine);

      SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

      SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iLineSrcStart,0);
      SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iLineSrcEnd,0);
      SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");

      iLineDestStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineDest,0);

      SendMessage(hwnd,SCI_INSERTTEXT,(WPARAM)iLineDestStart,(LPARAM)pLine);

      if (bLastLine) {
        SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)
          SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)
            SendMessage(hwnd,SCI_GETLINECOUNT,0,0)-2,0),0);
        SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)
          SendMessage(hwnd,SCI_GETLENGTH,0,0),0);
        SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");
      }

      LocalFree(pLine);

      if (iCurPos < iAnchorPos) {
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iCurLine+1,0);
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc+1,0);
      }
      else {
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iAnchorLine+1,0);
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineSrc+1,0);
      }
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);

      SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    }
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditModifyLines()
//
void EditModifyLines(HWND hwnd,LPCWSTR pwszPrefix,LPCWSTR pwszAppend)
{
  char  mszPrefix1[256*3] = "";
  char  mszPrefix2[256*3] = "";
  BOOL  bPrefixNum = FALSE;
  int   iPrefixNum = 0;
  int   iPrefixNumWidth = 1;
  char *pszPrefixNumPad = "";
  char  mszAppend1[256*3] = "";
  char  mszAppend2[256*3] = "";
  BOOL  bAppendNum = FALSE;
  int   iAppendNum = 0;
  int   iAppendNumWidth = 1;
  char *pszAppendNumPad = "";
  int   mbcp;

  int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

  //if (iSelStart == iSelEnd) {
  //  iSelStart = 0;
  //  iSelEnd   = SendMessage(hwnd,SCI_GETLENGTH,0,0);
  //}

  if (SendMessage(hwnd,SCI_GETCODEPAGE,0,0) == SC_CP_UTF8)
    mbcp = CP_UTF8;
  else
    mbcp = CP_ACP;

  if (lstrlen(pwszPrefix))
    WideCharToMultiByte(mbcp,0,pwszPrefix,-1,mszPrefix1,COUNTOF(mszPrefix1),NULL,NULL);
  if (lstrlen(pwszAppend))
    WideCharToMultiByte(mbcp,0,pwszAppend,-1,mszAppend1,COUNTOF(mszAppend1),NULL,NULL);

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
  {
    char *p;
    int  i;

    int iLine;

    int iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    int iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);

    //if (iSelStart > SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0))
    //  iLineStart++;

    if (iSelEnd <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd,0))
    {
      if (iLineEnd - iLineStart >= 1)
        iLineEnd--;
    }

    if (lstrlenA(mszPrefix1)) {

      p = mszPrefix1;
      while (!bPrefixNum && (p = StrStrA(p,"$("))) {

        if (StrCmpNA(p,"$(I)",CSTRLEN("$(I)")) == 0) {
          *p = 0;
          StrCpyA(mszPrefix2,p+CSTRLEN("$(I)"));
          bPrefixNum = TRUE;
          iPrefixNum = 0;
          for (i = iLineEnd - iLineStart; i >= 10; i = i / 10)
            iPrefixNumWidth++;
          pszPrefixNumPad = "";
        }

        else if (StrCmpNA(p,"$(0I)",CSTRLEN("$(0I)")) == 0) {
          *p = 0;
          StrCpyA(mszPrefix2,p+CSTRLEN("$(0I)"));
          bPrefixNum = TRUE;
          iPrefixNum = 0;
          for (i = iLineEnd - iLineStart; i >= 10; i = i / 10)
            iPrefixNumWidth++;
          pszPrefixNumPad = "0";
        }

        else if (StrCmpNA(p,"$(N)",CSTRLEN("$(N)")) == 0) {
          *p = 0;
          StrCpyA(mszPrefix2,p+CSTRLEN("$(N)"));
          bPrefixNum = TRUE;
          iPrefixNum = 1;
          for (i = iLineEnd - iLineStart + 1; i >= 10; i = i / 10)
            iPrefixNumWidth++;
          pszPrefixNumPad = "";
        }

        else if (StrCmpNA(p,"$(0N)",CSTRLEN("$(0N)")) == 0) {
          *p = 0;
          StrCpyA(mszPrefix2,p+CSTRLEN("$(0N)"));
          bPrefixNum = TRUE;
          iPrefixNum = 1;
          for (i = iLineEnd - iLineStart + 1; i >= 10; i = i / 10)
            iPrefixNumWidth++;
          pszPrefixNumPad = "0";
        }

        else if (StrCmpNA(p,"$(L)",CSTRLEN("$(L)")) == 0) {
          *p = 0;
          StrCpyA(mszPrefix2,p+CSTRLEN("$(L)"));
          bPrefixNum = TRUE;
          iPrefixNum = iLineStart+1;
          for (i = iLineEnd + 1; i >= 10; i = i / 10)
            iPrefixNumWidth++;
          pszPrefixNumPad = "";
        }

        else if (StrCmpNA(p,"$(0L)",CSTRLEN("$(0L)")) == 0) {
          *p = 0;
          StrCpyA(mszPrefix2,p+CSTRLEN("$(0L)"));
          bPrefixNum = TRUE;
          iPrefixNum = iLineStart+1;
          for (i = iLineEnd + 1; i >= 10; i = i / 10)
            iPrefixNumWidth++;
          pszPrefixNumPad = "0";
        }
        p += CSTRLEN("$(");
      }
    }

    if (lstrlenA(mszAppend1)) {

      p = mszAppend1;
      while (!bAppendNum && (p = StrStrA(p,"$("))) {

        if (StrCmpNA(p,"$(I)",CSTRLEN("$(I)")) == 0) {
          *p = 0;
          StrCpyA(mszAppend2,p+CSTRLEN("$(I)"));
          bAppendNum = TRUE;
          iAppendNum = 0;
          for (i = iLineEnd - iLineStart; i >= 10; i = i / 10)
            iAppendNumWidth++;
          pszAppendNumPad = "";
        }

        else if (StrCmpNA(p,"$(0I)",CSTRLEN("$(0I)")) == 0) {
          *p = 0;
          StrCpyA(mszAppend2,p+CSTRLEN("$(0I)"));
          bAppendNum = TRUE;
          iAppendNum = 0;
          for (i = iLineEnd - iLineStart; i >= 10; i = i / 10)
            iAppendNumWidth++;
          pszAppendNumPad = "0";
        }

        else if (StrCmpNA(p,"$(N)",CSTRLEN("$(N)")) == 0) {
          *p = 0;
          StrCpyA(mszAppend2,p+CSTRLEN("$(N)"));
          bAppendNum = TRUE;
          iAppendNum = 1;
          for (i = iLineEnd - iLineStart + 1; i >= 10; i = i / 10)
            iAppendNumWidth++;
          pszAppendNumPad = "";
        }

        else if (StrCmpNA(p,"$(0N)",CSTRLEN("$(0N)")) == 0) {
          *p = 0;
          StrCpyA(mszAppend2,p+CSTRLEN("$(0N)"));
          bAppendNum = TRUE;
          iAppendNum = 1;
          for (i = iLineEnd - iLineStart + 1; i >= 10; i = i / 10)
            iAppendNumWidth++;
          pszAppendNumPad = "0";
        }

        else if (StrCmpNA(p,"$(L)",CSTRLEN("$(L)")) == 0) {
          *p = 0;
          StrCpyA(mszAppend2,p+CSTRLEN("$(L)"));
          bAppendNum = TRUE;
          iAppendNum = iLineStart+1;
          for (i = iLineEnd + 1; i >= 10; i = i / 10)
            iAppendNumWidth++;
          pszAppendNumPad = "";
        }

        else if (StrCmpNA(p,"$(0L)",CSTRLEN("$(0L)")) == 0) {
          *p = 0;
          StrCpyA(mszAppend2,p+CSTRLEN("$(0L)"));
          bAppendNum = TRUE;
          iAppendNum = iLineStart+1;
          for (i = iLineEnd + 1; i >= 10; i = i / 10)
            iAppendNumWidth++;
          pszAppendNumPad = "0";
        }
        p += CSTRLEN("$(");
      }
    }

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

    for (iLine = iLineStart; iLine <= iLineEnd; iLine++)
    {
      int iPos;

      if (lstrlen(pwszPrefix)) {

        char mszInsert[512*3];
        lstrcpyA(mszInsert,mszPrefix1);

        if (bPrefixNum) {
          char tchFmt[64];
          char tchNum[64];
          wsprintfA(tchFmt,"%%%s%ii",pszPrefixNumPad,iPrefixNumWidth);
          wsprintfA(tchNum,tchFmt,iPrefixNum);
          lstrcatA(mszInsert,tchNum);
          lstrcatA(mszInsert,mszPrefix2);
          iPrefixNum++;
        }
        iPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
        SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iPos,0);
        SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iPos,0);
        SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)lstrlenA(mszInsert),(LPARAM)mszInsert);
      }

      if (lstrlen(pwszAppend)) {

        char mszInsert[512*3];
        lstrcpyA(mszInsert,mszAppend1);

        if (bAppendNum) {
          char tchFmt[64];
          char tchNum[64];
          wsprintfA(tchFmt,"%%%s%ii",pszAppendNumPad,iAppendNumWidth);
          wsprintfA(tchNum,tchFmt,iAppendNum);
          lstrcatA(mszInsert,tchNum);
          lstrcatA(mszInsert,mszAppend2);
          iAppendNum++;
        }
        iPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
        SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iPos,0);
        SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iPos,0);
        SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)lstrlenA(mszInsert),(LPARAM)mszInsert);
      }
    }
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

    //// Fix selection
    //if (iSelStart != iSelEnd && SendMessage(hwnd,SCI_GETTARGETEND,0,0) > SendMessage(hwnd,SCI_GETSELECTIONEND,0,0))
    //{
    //  int iCurPos = SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
    //  int iAnchorPos = SendMessage(hwnd,SCI_GETANCHOR,0,0);
    //  if (iCurPos > iAnchorPos)
    //    iCurPos = SendMessage(hwnd,SCI_GETTARGETEND,0,0);
    //  else
    //    iAnchorPos = SendMessage(hwnd,SCI_GETTARGETEND,0,0);
    //  SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
    //}

    // extend selection to start of first line
    // the above code is not required when last line has been excluded
    if (iSelStart != iSelEnd)
    {
      int iCurPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
      int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
      if (iCurPos < iAnchorPos) {
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0);
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0);
      }
      else {
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0);
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0);
      }
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
    }

  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditAlignText()
//
void EditAlignText(HWND hwnd,int nMode)
{
  #define BUFSIZE_ALIGN 1024

  int   mbcp;
  BOOL  bModified = FALSE;

  int iSelStart  = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd    = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  int iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (SendMessage(hwnd,SCI_GETCODEPAGE,0,0) == SC_CP_UTF8)
    mbcp = CP_UTF8;
  else
    mbcp = CP_ACP;

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
  {
    int iLine;
    int iMinIndent = BUFSIZE_ALIGN;
    int iMaxLength = 0;

    int iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    int iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);

    if (iSelEnd <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd,0))
    {
      if (iLineEnd - iLineStart >= 1)
        iLineEnd--;
    }

    for (iLine = iLineStart; iLine <= iLineEnd; iLine++) {

      int iLineEndPos    = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
      int iLineIndentPos = (int)SendMessage(hwnd,SCI_GETLINEINDENTPOSITION,(WPARAM)iLine,0);

      if (iLineIndentPos != iLineEndPos) {

        int iIndentCol = (int)SendMessage(hwnd,SCI_GETLINEINDENTATION,(WPARAM)iLine,0);
        int iEndCol;
        char ch;
        int iTail;

        iTail = iLineEndPos-1;
        ch = (char)SendMessage(hwnd,SCI_GETCHARAT,(WPARAM)iTail,0);
        while (iTail >= iLineStart && (ch == ' ' || ch == '\t'))
        {
          iTail--;
          ch = (char)SendMessage(hwnd,SCI_GETCHARAT,(WPARAM)iTail,0);
          iLineEndPos--;
        }
        iEndCol = (int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iLineEndPos,0);

        iMinIndent = min(iMinIndent,iIndentCol);
        iMaxLength = max(iMaxLength,iEndCol);
      }
    }

    if (iMaxLength < BUFSIZE_ALIGN) {

      for (iLine = iLineStart; iLine <= iLineEnd; iLine++)
      {
        int iIndentPos = (int)SendMessage(hwnd,SCI_GETLINEINDENTPOSITION,(WPARAM)iLine,0);
        int iEndPos    = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);

        if (iIndentPos == iEndPos && iEndPos > 0) {

          if (!bModified) {
            SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
            bModified = TRUE;
          }

          SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0),0);
          SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iEndPos,0);
          SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");
        }

        else {

          char  tchLineBuf[BUFSIZE_ALIGN*3] = "";
          WCHAR wchLineBuf[BUFSIZE_ALIGN*3] = L"";
          WCHAR *pWords[BUFSIZE_ALIGN*3/2];
          WCHAR *p = wchLineBuf;

          int iWords = 0;
          int iWordsLength = 0;
          int cchLine = (int)SendMessage(hwnd,SCI_GETLINE,(WPARAM)iLine,(LPARAM)tchLineBuf);

          if (!bModified) {
            SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
            bModified = TRUE;
          }

          MultiByteToWideChar(mbcp,0,tchLineBuf,cchLine,wchLineBuf,COUNTOF(wchLineBuf));
          StrTrim(wchLineBuf,L"\r\n\t ");

          while (*p) {
            if (*p != L' ' && *p != L'\t') {
              pWords[iWords++] = p++;
              iWordsLength++;
              while (*p && *p != L' ' && *p != L'\t') {
                p++;
                iWordsLength++;
              }
            }
            else
              *p++ = 0;
          }

          if (iWords > 0) {

            if (nMode == ALIGN_JUSTIFY || nMode == ALIGN_JUSTIFY_EX) {

              BOOL bNextLineIsBlank = FALSE;
              if (nMode == ALIGN_JUSTIFY_EX) {

                if (SendMessage(hwnd,SCI_GETLINECOUNT,0,0) <= iLine+1)
                  bNextLineIsBlank = TRUE;

                else {

                  int iLineEndPos    = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine+1,0);
                  int iLineIndentPos = (int)SendMessage(hwnd,SCI_GETLINEINDENTPOSITION,(WPARAM)iLine+1,0);

                  if (iLineIndentPos == iLineEndPos)
                    bNextLineIsBlank = TRUE;
                }
              }

              if ((nMode == ALIGN_JUSTIFY || nMode == ALIGN_JUSTIFY_EX) &&
                  iWords > 1 && iWordsLength >= 2 &&
                  ((nMode != ALIGN_JUSTIFY_EX || !bNextLineIsBlank || iLineStart == iLineEnd) ||
                  (bNextLineIsBlank && iWordsLength > (iMaxLength - iMinIndent) * 0.75))) {

                int iGaps = iWords - 1;
                int iSpacesPerGap = (iMaxLength - iMinIndent - iWordsLength) / iGaps;
                int iExtraSpaces = (iMaxLength - iMinIndent - iWordsLength) % iGaps;
                int i,j;
                int iPos;

                WCHAR wchNewLineBuf[BUFSIZE_ALIGN*3];
                StrCpy(wchNewLineBuf,pWords[0]);
                p = StrEnd(wchNewLineBuf);

                for (i = 1; i < iWords; i++) {
                  for (j = 0; j < iSpacesPerGap; j++) {
                    *p++ = L' ';
                    *p = 0;
                  }
                  if (i > iGaps - iExtraSpaces) {
                    *p++ = L' ';
                    *p = 0;
                  }
                  StrCat(p,pWords[i]);
                  p = StrEnd(p);
                }

                WideCharToMultiByte(mbcp,0,wchNewLineBuf,-1,tchLineBuf,COUNTOF(tchLineBuf),NULL,NULL);

                iPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
                SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iPos,0);
                iPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
                SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iPos,0);
                SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)lstrlenA(tchLineBuf),(LPARAM)tchLineBuf);

                SendMessage(hwnd,SCI_SETLINEINDENTATION,(WPARAM)iLine,(LPARAM)iMinIndent);
              }
              else {

                int i;
                int iPos;

                WCHAR wchNewLineBuf[BUFSIZE_ALIGN];
                StrCpy(wchNewLineBuf,pWords[0]);
                p = StrEnd(wchNewLineBuf);

                for (i = 1; i < iWords; i++) {
                  *p++ = L' ';
                  *p = 0;
                  StrCat(wchNewLineBuf,pWords[i]);
                  p = StrEnd(p);
                }

                WideCharToMultiByte(mbcp,0,wchNewLineBuf,-1,tchLineBuf,COUNTOF(tchLineBuf),NULL,NULL);

                iPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
                SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iPos,0);
                iPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
                SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iPos,0);
                SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)lstrlenA(tchLineBuf),(LPARAM)tchLineBuf);

                SendMessage(hwnd,SCI_SETLINEINDENTATION,(WPARAM)iLine,(LPARAM)iMinIndent);
              }
            }
            else {

              int iExtraSpaces = iMaxLength - iMinIndent - iWordsLength - iWords + 1;
              int iOddSpaces   = iExtraSpaces % 2;
              int i;
              int iPos;

              WCHAR wchNewLineBuf[BUFSIZE_ALIGN*3] = L"";
              p = wchNewLineBuf;

              if (nMode == ALIGN_RIGHT) {
                for (i = 0; i < iExtraSpaces; i++)
                  *p++ = L' ';
                *p = 0;
              }
              if (nMode == ALIGN_CENTER) {
                for (i = 1; i < iExtraSpaces - iOddSpaces; i+=2)
                  *p++ = L' ';
                *p = 0;
              }
              for (i = 0; i < iWords; i++) {
                StrCat(p,pWords[i]);
                if (i < iWords-1)
                  StrCat(p,L" ");
                if (nMode == ALIGN_CENTER && iWords > 1 && iOddSpaces > 0 && i + 1 >= iWords / 2) {
                  StrCat(p,L" ");
                  iOddSpaces--;
                }
                p = StrEnd(p);
              }

              WideCharToMultiByte(mbcp,0,wchNewLineBuf,-1,tchLineBuf,COUNTOF(tchLineBuf),NULL,NULL);

              if (nMode == ALIGN_RIGHT || nMode == ALIGN_CENTER) {
                SendMessage(hwnd,SCI_SETLINEINDENTATION,(WPARAM)iLine,(LPARAM)iMinIndent);
                iPos = (int)SendMessage(hwnd,SCI_GETLINEINDENTPOSITION,(WPARAM)iLine,0);
              }
              else
                iPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
              SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iPos,0);
              iPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
              SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iPos,0);
              SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)lstrlenA(tchLineBuf),(LPARAM)tchLineBuf);

              if (nMode == ALIGN_LEFT)
                SendMessage(hwnd,SCI_SETLINEINDENTATION,(WPARAM)iLine,(LPARAM)iMinIndent);
            }
          }
        }
      }
      if (bModified)
        SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    }
    else
      MsgBox(MBINFO,IDS_BUFFERTOOSMALL);

    if (iCurPos < iAnchorPos) {
      iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0);
      iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0);
    }
    else {
      iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0);
      iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0);
    }
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);

  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditEncloseSelection()
//
void EditEncloseSelection(HWND hwnd,LPCWSTR pwszOpen,LPCWSTR pwszClose)
{
  char  mszOpen[256*3] = "";
  char  mszClose[256*3] = "";
  int   mbcp;

  int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

  if (SendMessage(hwnd,SCI_GETCODEPAGE,0,0) == SC_CP_UTF8)
    mbcp = CP_UTF8;
  else
    mbcp = CP_ACP;

  if (lstrlen(pwszOpen))
    WideCharToMultiByte(mbcp,0,pwszOpen,-1,mszOpen,COUNTOF(mszOpen),NULL,NULL);
  if (lstrlen(pwszClose))
    WideCharToMultiByte(mbcp,0,pwszClose,-1,mszClose,COUNTOF(mszClose),NULL,NULL);

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
  {

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

    if (lstrlenA(mszOpen)) {
      SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iSelStart,0);
      SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iSelStart,0);
      SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)lstrlenA(mszOpen),(LPARAM)mszOpen);
    }

    if (lstrlenA(mszClose)) {
      SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iSelEnd + lstrlenA(mszOpen),0);
      SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iSelEnd + lstrlenA(mszOpen),0);
      SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)lstrlenA(mszClose),(LPARAM)mszClose);
    }

    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

    // Fix selection
    if (iSelStart == iSelEnd)
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iSelStart + lstrlenA(mszOpen),(WPARAM)iSelStart + lstrlenA(mszOpen));

    else {
      int iCurPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
      int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
      if (iCurPos < iAnchorPos) {
        iCurPos = iSelStart + lstrlenA(mszOpen);
        iAnchorPos = iSelEnd + lstrlenA(mszOpen);
      }
      else {
        iAnchorPos = iSelStart + lstrlenA(mszOpen);
        iCurPos = iSelEnd + lstrlenA(mszOpen);
      }
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
    }

  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditToggleLineComments()
//
void EditToggleLineComments(HWND hwnd,LPCWSTR pwszComment,BOOL bInsertAtStart)
{
  char  mszComment[256*3] = "";
  int   cchComment;
  int   mbcp;
  int   iAction = 0;

  int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  int iCurPos   = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);

  if (SendMessage(hwnd,SCI_GETCODEPAGE,0,0) == SC_CP_UTF8)
    mbcp = CP_UTF8;
  else
    mbcp = CP_ACP;

  if (lstrlen(pwszComment))
    WideCharToMultiByte(mbcp,0,pwszComment,-1,mszComment,COUNTOF(mszComment),NULL,NULL);
  cchComment = lstrlenA(mszComment);

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0) && cchComment)
  {
    int iLine;
    int iCommentCol = 0;

    int iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    int iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);

    if (iSelEnd <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd,0))
    {
      if (iLineEnd - iLineStart >= 1)
        iLineEnd--;
    }

    if (!bInsertAtStart) {
      iCommentCol = 1024;
      for (iLine = iLineStart; iLine <= iLineEnd; iLine++) {
        int iLineEndPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
        int iLineIndentPos = (int)SendMessage(hwnd,SCI_GETLINEINDENTPOSITION,(WPARAM)iLine,0);
        if (iLineIndentPos != iLineEndPos) {
          int iIndentColumn = (int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iLineIndentPos,0);
          iCommentCol = min(iCommentCol,iIndentColumn);
        }
      }
    }

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

    for (iLine = iLineStart; iLine <= iLineEnd; iLine++)
    {
      int iCommentPos;
      int iIndentPos = (int)SendMessage(hwnd,SCI_GETLINEINDENTPOSITION,(WPARAM)iLine,0);
      char tchBuf[32];
      struct TextRange tr;

      if (iIndentPos == SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0))
        continue;

      tr.chrg.cpMin = iIndentPos;
      tr.chrg.cpMax = tr.chrg.cpMin + min(31,cchComment);
      tr.lpstrText = tchBuf;
      SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr);

      if (StrCmpNIA(tchBuf,mszComment,cchComment) == 0) {
        switch (iAction) {
          case 0:
            iAction = 2;
          case 2:
            SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iIndentPos,0);
            SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iIndentPos+cchComment,0);
            SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");
            break;
          case 1:
            break;
        }
      }
      else {
        switch (iAction) {
          case 0:
            iAction = 1;
          case 1:
            iCommentPos = (int)SendMessage(hwnd,SCI_FINDCOLUMN,(WPARAM)iLine,(LPARAM)iCommentCol);
            SendMessage(hwnd,SCI_INSERTTEXT,(WPARAM)iCommentPos,(LPARAM)mszComment);
            break;
          case 2:
            break;
        }
      }
    }
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

    if (iSelStart != iSelEnd)
    {
      int iAnchorPos;
      if (iCurPos == iSelStart) {
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0);
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0);
      }
      else {
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0);
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0);
      }
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
    }

  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditPadWithSpaces()
//
void EditPadWithSpaces(HWND hwnd,BOOL bSkipEmpty,BOOL bNoUndoGroup)
{
  char *pmszPadStr;
  int iMaxColumn = 0;
  int iLine;
  BOOL bIsRectangular = FALSE;
  BOOL bReducedSelection = FALSE;

  int iSelStart;
  int iSelEnd;

  int iLineStart;
  int iLineEnd;

  int iRcCurLine;
  int iRcAnchorLine;
  int iRcCurCol;
  int iRcAnchorCol;

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {

    iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

    iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);

    if (iLineStart == iLineEnd) {
      iLineStart = 0;
      iLineEnd = (int)SendMessage(hwnd,SCI_GETLINECOUNT,0,0) -1;
    }

    else {
      if (iSelEnd <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd,0)) {
        if (iLineEnd - iLineStart >= 1) {
          iLineEnd--;
          bReducedSelection = TRUE;
        }
      }
    }

    for (iLine = iLineStart; iLine <= iLineEnd; iLine++) {

      int iPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
      iMaxColumn = max(iMaxColumn,(int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iPos,0));
    }
  }
  else {

    int iCurPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
    int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

    iRcCurLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iCurPos,0);
    iRcAnchorLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iAnchorPos,0);

    iRcCurCol = (int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iCurPos,0);
    iRcAnchorCol = (int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iAnchorPos,0);

    bIsRectangular = TRUE;

    iLineStart = 0;
    iLineEnd = (int)SendMessage(hwnd,SCI_GETLINECOUNT,0,0) -1;

    for (iLine = iLineStart; iLine <= iLineEnd; iLine++) {

      int iPos = (int)SendMessage(hwnd,SCI_GETLINESELENDPOSITION,(WPARAM)iLine,0);
      if (iPos != INVALID_POSITION)
        iMaxColumn = max(iMaxColumn,(int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iPos,0));
    }
  }

  pmszPadStr = LocalAlloc(LPTR,(iMaxColumn +1 )* sizeof(char));
  if (pmszPadStr) {

    FillMemory(pmszPadStr,LocalSize(pmszPadStr),' ');

    if (!bNoUndoGroup)
      SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

    for (iLine = iLineStart; iLine <= iLineEnd; iLine++) {

      int iPos;
      int iPadLen;
      int iLineSelEndPos;

      iLineSelEndPos = (int)SendMessage(hwnd,SCI_GETLINESELENDPOSITION,(WPARAM)iLine,0);
      if (bIsRectangular && INVALID_POSITION == iLineSelEndPos)
        continue;

      iPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
      if (bIsRectangular && iPos > iLineSelEndPos)
        continue;
      if (bSkipEmpty && (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0) >= iPos)
        continue;

      iPadLen = iMaxColumn - (int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iPos,0);

      SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iPos,0);
      SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iPos,0);
      SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)iPadLen,(LPARAM)pmszPadStr);
    }
    if (!bNoUndoGroup)
      SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
  }

  if (!bIsRectangular &&
      SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0) !=
      SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0))
  {
    int iCurPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
    int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
    if (iCurPos < iAnchorPos) {
      iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0);
      if (!bReducedSelection)
        iAnchorPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLineEnd,0);
      else
        iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0);
    }
    else {
      iAnchorPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0);
      if (!bReducedSelection)
        iCurPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLineEnd,0);
      else
        iCurPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0);
    }
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
  }

  else if (bIsRectangular) {
    int iCurPos = (int)SendMessage(hwnd,SCI_FINDCOLUMN,(WPARAM)iRcCurLine,(LPARAM)iRcCurCol);
    int iAnchorPos = (int)SendMessage(hwnd,SCI_FINDCOLUMN,(WPARAM)iRcAnchorLine,(LPARAM)iRcAnchorCol);
    SendMessage(hwnd,SCI_SETRECTANGULARSELECTIONCARET,(WPARAM)iCurPos,0);
    SendMessage(hwnd,SCI_SETRECTANGULARSELECTIONANCHOR,(WPARAM)iAnchorPos,0);
  }
}


//=============================================================================
//
//  EditStripFirstCharacter()
//
void EditStripFirstCharacter(HWND hwnd)
{
  int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

  if (iSelStart == iSelEnd) {
    iSelStart = 0;
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  }

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
  {
    int iLine;

    int iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    int iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);

    if (iSelStart > SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0))
      iLineStart++;

    if (iSelEnd <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd,0))
      iLineEnd--;

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

    for (iLine = iLineStart; iLine <= iLineEnd; iLine++)
    {
      int iPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
      if (SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0)- iPos > 0)
      {
        SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iPos,0);
        SendMessage(hwnd,SCI_SETTARGETEND,
          (WPARAM)SendMessage(hwnd,SCI_POSITIONAFTER,(WPARAM)iPos,0),0);
        SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");
      }
    }
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditStripLastCharacter()
//
void EditStripLastCharacter(HWND hwnd)
{
  int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

  if (iSelStart == iSelEnd) {
    iSelStart = 0;
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  }

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
  {
    int iLine;

    int iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    int iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);

    if (iSelStart >= SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLineStart,0))
      iLineStart++;

    if (iSelEnd < SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLineEnd,0))
      iLineEnd--;

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

    for (iLine = iLineStart; iLine <= iLineEnd; iLine++)
    {
      int iStartPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
      int iEndPos   = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0);
      if (iEndPos - iStartPos > 0)
      {
        SendMessage(hwnd,SCI_SETTARGETSTART,
          (WPARAM)SendMessage(hwnd,SCI_POSITIONBEFORE,(WPARAM)iEndPos,0),0);
        SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iEndPos,0);
        SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");
      }
    }
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditStripTrailingBlanks()
//
void EditStripTrailingBlanks(HWND hwnd,BOOL bIgnoreSelection)
{
  // Check if there is any selection... simply use a regular expression replace!
  if (!bIgnoreSelection &&
    (SendMessage(hwnd,SCI_GETSELECTIONEND,0,0) - SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0) != 0))
  {
    if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
    {
      EDITFINDREPLACE efrTrim = { "[ \t]+$", "", "", "", SCFIND_REGEXP, 0, 0, 0, 0, 0, hwnd };
      EditReplaceAllInSelection(hwnd,&efrTrim,FALSE);
    }
    else
      MsgBox(MBINFO,IDS_SELRECT);
  }
  // Code from SciTE...
  else
  {
    int line;
    int maxLines;
    int lineStart;
    int lineEnd;
    int i;
    char ch;

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    maxLines = (int)SendMessage(hwnd,SCI_GETLINECOUNT,0,0);
    for (line = 0; line < maxLines; line++)
    {
      lineStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,line,0);
      lineEnd = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,line,0);
      i = lineEnd-1;
      ch = (char)SendMessage(hwnd,SCI_GETCHARAT,i,0);
      while ((i >= lineStart) && ((ch == ' ') || (ch == '\t')))
      {
        i--;
        ch = (char)SendMessage(hwnd,SCI_GETCHARAT,i,0);
      }
      if (i < (lineEnd-1))
      {
        SendMessage(hwnd,SCI_SETTARGETSTART,i + 1,0);
        SendMessage(hwnd,SCI_SETTARGETEND,lineEnd,0);
        SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");
      }
    }
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
  }
}


//=============================================================================
//
//  EditCompressSpaces()
//
void EditCompressSpaces(HWND hwnd)
{
  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
  {
    int iSelStart  = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    int iSelEnd    = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
    int iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
    int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
    int iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    int iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);
    int iLength    = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);

    char* pszIn;
    char* pszOut;
    BOOL bIsLineStart, bIsLineEnd;
    BOOL bModified = FALSE;

    if (iSelStart != iSelEnd) {
      int cch = (int)SendMessage(hwnd,SCI_GETSELTEXT,0,0);
      pszIn = LocalAlloc(LPTR,cch);
      pszOut = LocalAlloc(LPTR,cch);
      SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)pszIn);
      bIsLineStart =
        (iSelStart == SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0));
      bIsLineEnd =
        (iSelEnd == SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLineEnd,0));
    }
    else {
      int cch = iLength + 1;
      pszIn = LocalAlloc(GPTR,cch);
      pszOut = LocalAlloc(GPTR,cch);
      SendMessage(hwnd,SCI_GETTEXT,(WPARAM)cch,(LPARAM)pszIn);
      bIsLineStart = TRUE;
      bIsLineEnd   = TRUE;
    }

    if (pszIn && pszOut) {
      char *ci, *co = pszOut;
      for (ci = pszIn; *ci; ci++) {
        if (*ci == ' ' || *ci == '\t') {
          if (*ci == '\t')
            bModified = TRUE;
          while (*(ci+1) == ' ' || *(ci+1) == '\t') {
            ci++;
            bModified = TRUE;
          }
          if (!bIsLineStart && (*(ci+1) != '\n' && *(ci+1) != '\r'))
            *co++ = ' ';
          else
            bModified = TRUE;
        }
        else {
          if (*ci == '\n' || *ci == '\r')
            bIsLineStart = TRUE;
          else
            bIsLineStart = FALSE;
          *co++ = *ci;
        }
      }
      if (bIsLineEnd && co > pszOut && *(co-1) == ' ') {
        *--co = 0;
        bModified = TRUE;
      }

      if (bModified) {
        if (iSelStart != iSelEnd)
          SendMessage(hwnd,SCI_TARGETFROMSELECTION,0,0);
        else {
          SendMessage(hwnd,SCI_SETTARGETSTART,0,0);
          SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iLength,0);
        }
        SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
        SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)-1,(LPARAM)pszOut);
        if (iCurPos > iAnchorPos) {
          iCurPos    = (int)SendMessage(hwnd,SCI_GETTARGETEND,0,0);
          iAnchorPos = (int)SendMessage(hwnd,SCI_GETTARGETSTART,0,0);
          SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
        }
        else if (iCurPos < iAnchorPos) {
          iCurPos    = (int)SendMessage(hwnd,SCI_GETTARGETSTART,0,0);
          iAnchorPos = (int)SendMessage(hwnd,SCI_GETTARGETEND,0,0);
          SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
        }
        SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
      }
    }
    if (pszIn)
      LocalFree(pszIn);
    if (pszOut)
      LocalFree(pszOut);
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditRemoveBlankLines()
//
void EditRemoveBlankLines(HWND hwnd,BOOL bMerge)
{
  int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

  if (iSelStart == iSelEnd) {
    iSelStart = 0;
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  }

  if (SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
  {
    int iLine;

    int iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    int iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);

    if (iSelStart > SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0))
      iLineStart++;

    if (iSelEnd <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd,0) &&
        iLineEnd != SendMessage(hwnd,SCI_GETLINECOUNT,0,0)-1)
      iLineEnd--;

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

    for (iLine = iLineStart; iLine <= iLineEnd; )
    {
      int nBlanks = 0;
      while (iLine + nBlanks <= iLineEnd &&
              SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine + nBlanks,0) ==
              SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine + nBlanks,0))
        nBlanks++;

      if (nBlanks == 0 || (nBlanks == 1 && bMerge))
        iLine += nBlanks + 1;

      else {
        int iTargetStart;
        int iTargetEnd;

        if (bMerge)
          nBlanks--;
        iTargetStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
        iTargetEnd   = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine + nBlanks,0);
        SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iTargetStart,0);
        SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iTargetEnd,0);
        SendMessage(hwnd,SCI_REPLACETARGET,0,(LPARAM)"");
        if (bMerge)
          iLine++;
        iLineEnd -= nBlanks;
      }
    }
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
  }
  else
    MsgBox(MBINFO,IDS_SELRECT);
}


//=============================================================================
//
//  EditWrapToColumn()
//
void EditWrapToColumn(HWND hwnd,int nColumn/*,int nTabWidth*/)
{
  char* pszText;
  LPWSTR pszTextW;
  int cchTextW;
  int iTextW;
  LPWSTR pszConvW;
  int cchConvW;
  int cchConvM;
  int iLineLength;
  int iLine;
  int iCurPos;
  int iAnchorPos;
  int iSelStart;
  int iSelEnd;
  int iSelCount;
  UINT cpEdit;
  struct TextRange tr;
  int   cEOLMode;
  WCHAR wszEOL[] = L"\r\n";
  int   cchEOL = 2;
  BOOL bModified = FALSE;

  if (SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {
    MsgBox(MBINFO,IDS_SELRECT);
    return;
  }

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos == iAnchorPos) /*{
    iSelStart = 0;
    iSelEnd   = SendMessage(hwnd,SCI_GETLENGTH,0,0);
  }*/
    return;

  else {
    iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  }

  iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
  iSelStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);

  iSelCount = iSelEnd - iSelStart;

  pszText = GlobalAlloc(GPTR,(iSelCount)+2);
  if (pszText == NULL)
    return;

  pszTextW = GlobalAlloc(GPTR,(iSelCount*2)+2);
  if (pszTextW == NULL) {
    GlobalFree(pszText);
    return;
  }

  tr.chrg.cpMin = iSelStart;
  tr.chrg.cpMax = iSelEnd;
  tr.lpstrText = pszText;
  SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr);

  cpEdit = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);

  cchTextW = MultiByteToWideChar(cpEdit,0,pszText,iSelCount,pszTextW,(int)GlobalSize(pszTextW)/sizeof(WCHAR));
  GlobalFree(pszText);

  pszConvW = GlobalAlloc(GPTR,cchTextW*sizeof(WCHAR)*3+2);
  if (pszConvW == NULL) {
    GlobalFree(pszTextW);
    return;
  }

  cEOLMode = (int)SendMessage(hwnd,SCI_GETEOLMODE,0,0);
  if (cEOLMode == SC_EOL_CR)
    cchEOL = 1;
  else if (cEOLMode == SC_EOL_LF) {
    cchEOL = 1; wszEOL[0] = L'\n';
  }

  cchConvW = 0;
  iLineLength = 0;

#define ISDELIMITER(wc) StrChr(L",;.:-+%&||/*?!\"\'~?=",wc)
#define ISWHITE(wc) StrChr(L" \t",wc)
#define ISWORDEND(wc) (/*ISDELIMITER(wc) ||*/ StrChr(L" \t\r\n",wc))

  for (iTextW = 0; iTextW < cchTextW; iTextW++)
  {
    WCHAR w;
    w = pszTextW[iTextW];

    //if (ISDELIMITER(w))
    //{
    //  int iNextWordLen = 0;
    //  WCHAR w2 = pszTextW[iTextW + 1];

    //  if (iLineLength + iNextWordLen + 1 > nColumn) {
    //    pszConvW[cchConvW++] = wszEOL[0];
    //    if (cchEOL > 1)
    //      pszConvW[cchConvW++] = wszEOL[1];
    //    iLineLength = 0;
    //    bModified = TRUE;
    //  }

    //  while (w2 != L'\0' && !ISWORDEND(w2)) {
    //    iNextWordLen++;
    //    w2 = pszTextW[iTextW + iNextWordLen + 1];
    //  }

    //  if (ISDELIMITER(w2) && iNextWordLen > 0) // delimiters go with the word
    //    iNextWordLen++;

    //  pszConvW[cchConvW++] = w;
    //  iLineLength++;

    //  if (iNextWordLen > 0)
    //  {
    //    if (iLineLength + iNextWordLen + 1 > nColumn) {
    //      pszConvW[cchConvW++] = wszEOL[0];
    //      if (cchEOL > 1)
    //        pszConvW[cchConvW++] = wszEOL[1];
    //      iLineLength = 0;
    //      bModified = TRUE;
    //    }
    //  }
    //}

    if (ISWHITE(w))
    {
      int iNextWordLen = 0;
      WCHAR w2;

      while (pszTextW[iTextW+1] == L' ' || pszTextW[iTextW+1] == L'\t') {
        iTextW++;
        bModified = TRUE;
      } // Modified: left out some whitespaces

      w2 = pszTextW[iTextW + 1];

      while (w2 != L'\0' && !ISWORDEND(w2)) {
        iNextWordLen++;
        w2 = pszTextW[iTextW + iNextWordLen + 1];
      }

      //if (ISDELIMITER(w2) /*&& iNextWordLen > 0*/) // delimiters go with the word
      //  iNextWordLen++;

      if (iNextWordLen > 0)
      {
        if (iLineLength + iNextWordLen + 1 > nColumn) {
          pszConvW[cchConvW++] = wszEOL[0];
          if (cchEOL > 1)
            pszConvW[cchConvW++] = wszEOL[1];
          iLineLength = 0;
          bModified = TRUE;
        }
        else {
          if (iLineLength > 0) {
            pszConvW[cchConvW++] = L' ';
            iLineLength++;
          }
        }
      }
    }
    else
    {
      pszConvW[cchConvW++] = w;
      if (w == L'\r' || w == L'\n') {
        iLineLength = 0;
      }
      else {
        iLineLength++;
      }
    }
  }

  GlobalFree(pszTextW);

  if (bModified) {
    pszText = GlobalAlloc(GPTR,cchConvW * 3);

    cchConvM = WideCharToMultiByte(cpEdit,0,pszConvW,cchConvW,pszText,(int)GlobalSize(pszText),NULL,NULL);
    GlobalFree(pszConvW);

    if (iAnchorPos > iCurPos) {
      iCurPos = iSelStart;
      iAnchorPos = iSelStart + cchConvM;
    }
    else {
      iAnchorPos = iSelStart;
      iCurPos = iSelStart + cchConvM;
    }

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iSelStart,0);
    SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iSelEnd,0);
    SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)cchConvM,(LPARAM)pszText);
    //SendMessage(hwnd,SCI_CLEAR,0,0);
    //SendMessage(hwnd,SCI_ADDTEXT,(WPARAM)cchConvW,(LPARAM)pszText);
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

    GlobalFree(pszText);
  }

  else
    GlobalFree(pszConvW);
}


//=============================================================================
//
//  EditJoinLinesEx()
//
void EditJoinLinesEx(HWND hwnd)
{
  char* pszText;
  char* pszJoin;
  int   cchJoin = 0;
  int i;
  int iLine;
  int iCurPos;
  int iAnchorPos;
  int iSelStart;
  int iSelEnd;
  int iSelCount;
  struct TextRange tr;
  int  cEOLMode;
  char szEOL[] = "\r\n";
  int  cchEOL = 2;
  BOOL bModified = FALSE;

  if (SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {
    MsgBox(MBINFO,IDS_SELRECT);
    return;
  }

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos == iAnchorPos)
    return;

  else {
    iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  }

  iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
  iSelStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);

  iSelCount = iSelEnd - iSelStart;

  pszText = LocalAlloc(LPTR,(iSelCount)+2);
  if (pszText == NULL)
    return;

  pszJoin = LocalAlloc(LPTR,LocalSize(pszText));
  if (pszJoin == NULL) {
    LocalFree(pszText);
    return;
  }

  tr.chrg.cpMin = iSelStart;
  tr.chrg.cpMax = iSelEnd;
  tr.lpstrText = pszText;
  SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr);

  cEOLMode = (int)SendMessage(hwnd,SCI_GETEOLMODE,0,0);
  if (cEOLMode == SC_EOL_CR)
    cchEOL = 1;
  else if (cEOLMode == SC_EOL_LF) {
    cchEOL = 1;
    szEOL[0] = '\n';
  }

  cchJoin = 0;
  for (i = 0; i < iSelCount; i++)
  {
    if (pszText[i] == '\r' || pszText[i] == '\n') {
      if (pszText[i] == '\r' && pszText[i+1] == '\n')
        i++;
      if (!StrChrA("\r\n",pszText[i+1]) && pszText[i+1] != 0) {
        pszJoin[cchJoin++] = ' ';
        bModified = TRUE;
      }
      else {
        while (StrChrA("\r\n",pszText[i+1])) {
          i++;
          bModified = TRUE;
        }
        if (pszText[i+1] != 0) {
          pszJoin[cchJoin++] = szEOL[0];
          if (cchEOL > 1)
            pszJoin[cchJoin++] = szEOL[1];
          if (cchJoin > cchEOL) {
            pszJoin[cchJoin++] = szEOL[0];
            if (cchEOL > 1)
              pszJoin[cchJoin++] = szEOL[1];
          }
        }
      }
    }
    else {
      pszJoin[cchJoin++] = pszText[i];
    }
  }

  LocalFree(pszText);

  if (bModified) {
    if (iAnchorPos > iCurPos) {
      iCurPos = iSelStart;
      iAnchorPos = iSelStart + cchJoin;
    }
    else {
      iAnchorPos = iSelStart;
      iCurPos = iSelStart + cchJoin;
    }

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iSelStart,0);
    SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iSelEnd,0);
    SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)cchJoin,(LPARAM)pszJoin);
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
  }

  LocalFree(pszJoin);
}


//=============================================================================
//
//  EditSortLines()
//
typedef struct _SORTLINE {
  WCHAR *pwszLine;
  WCHAR *pwszSortEntry;
} SORTLINE;

typedef int (__stdcall *FNSTRCMP)(LPCWSTR,LPCWSTR);
static FNSTRCMP pfnStrCmpLogicalW;

int CmpStd(const void *s1, const void *s2) {
  int cmp = StrCmp(((SORTLINE*)s1)->pwszSortEntry,((SORTLINE*)s2)->pwszSortEntry);
  return (cmp) ? cmp : StrCmp(((SORTLINE*)s1)->pwszLine,((SORTLINE*)s2)->pwszLine);
}

int CmpStdRev(const void *s1, const void *s2) {
  int cmp = -1 * StrCmp(((SORTLINE*)s1)->pwszSortEntry,((SORTLINE*)s2)->pwszSortEntry);
  return (cmp) ? cmp :  -1 * StrCmp(((SORTLINE*)s1)->pwszLine,((SORTLINE*)s2)->pwszLine);
}

int CmpLogical(const void *s1, const void *s2) {
  int cmp = (int)pfnStrCmpLogicalW(((SORTLINE*)s1)->pwszSortEntry,((SORTLINE*)s2)->pwszSortEntry);
  if (cmp == 0)
    cmp = (int)pfnStrCmpLogicalW(((SORTLINE*)s1)->pwszLine,((SORTLINE*)s2)->pwszLine);
  if (cmp)
    return cmp;
  else {
    cmp = StrCmp(((SORTLINE*)s1)->pwszSortEntry,((SORTLINE*)s2)->pwszSortEntry);
    return (cmp) ? cmp : StrCmp(((SORTLINE*)s1)->pwszLine,((SORTLINE*)s2)->pwszLine);
  }
}

int CmpLogicalRev(const void *s1, const void *s2) {
  int cmp = -1 * (int)pfnStrCmpLogicalW(((SORTLINE*)s1)->pwszSortEntry,((SORTLINE*)s2)->pwszSortEntry);
  if (cmp == 0)
    cmp = -1 * (int)pfnStrCmpLogicalW(((SORTLINE*)s1)->pwszLine,((SORTLINE*)s2)->pwszLine);
  if (cmp)
    return cmp;
  else {
    cmp = -1 * StrCmp(((SORTLINE*)s1)->pwszSortEntry,((SORTLINE*)s2)->pwszSortEntry);
    return (cmp) ? cmp : -1 * StrCmp(((SORTLINE*)s1)->pwszLine,((SORTLINE*)s2)->pwszLine);
  }
}

void EditSortLines(HWND hwnd,int iSortFlags)
{
  int iCurPos;
  int iAnchorPos;
  int iSelStart;
  int iSelEnd;
  int iLineStart;
  int iLineEnd;
  int iLineCount;

  BOOL bIsRectangular = FALSE;
  int iRcCurLine;
  int iRcAnchorLine;
  int iRcCurCol;
  int iRcAnchorCol;

  int  i, iLine;
  int  cchTotal = 0;
  int  ichlMax  = 3;

  SORTLINE *pLines;
  char  *pmszResult;
  char  *pmszBuf;

  UINT uCodePage;
  DWORD cEOLMode;
  char mszEOL[] = "\r\n";

  UINT iTabWidth;
  UINT iSortColumn;

  BOOL bLastDup = FALSE;
  FNSTRCMP pfnStrCmp;

  pfnStrCmpLogicalW = (FNSTRCMP)GetProcAddress(GetModuleHandle(L"shlwapi"),"StrCmpLogicalW");
  pfnStrCmp = (iSortFlags & SORT_NOCASE) ? StrCmpIW : StrCmpW;

  iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos == iAnchorPos)
    return;

  if (SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {

    iRcCurLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iCurPos,0);
    iRcAnchorLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iAnchorPos,0);

    iRcCurCol = (int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iCurPos,0);
    iRcAnchorCol = (int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iAnchorPos,0);

    bIsRectangular = TRUE;

    iLineStart = min(iRcCurLine,iRcAnchorLine);
    iLineEnd   = max(iRcCurLine,iRcAnchorLine);

    iSortColumn = min(iRcCurCol,iRcAnchorCol);
  }

  else {

    iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

    iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    iSelStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);

    iLineStart = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    iLineEnd   = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);

    if (iSelEnd <= SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd,0))
      iLineEnd--;

    iSortColumn = (UINT)SendMessage(hwnd,SCI_GETCOLUMN,
      (WPARAM)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0),0);
  }

  iLineCount = iLineEnd - iLineStart +1;
  if (iLineCount < 2)
    return;

  uCodePage = (SendMessage(hwnd,SCI_GETCODEPAGE,0,0) == SC_CP_UTF8) ? CP_UTF8 : CP_ACP;

  cEOLMode = (DWORD)SendMessage(hwnd,SCI_GETEOLMODE,0,0);
  if (cEOLMode == SC_EOL_CR) {
    mszEOL[1] = 0;
  }
  else if (cEOLMode == SC_EOL_LF) {
    mszEOL[0] = '\n';
    mszEOL[1] = 0;
  }

  iTabWidth = (UINT)SendMessage(hwnd,SCI_GETTABWIDTH,0,0);

  SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
  if (bIsRectangular)
    EditPadWithSpaces(hwnd,!(iSortFlags & SORT_SHUFFLE),TRUE);

  pLines = LocalAlloc(LPTR,sizeof(SORTLINE) * iLineCount);
  i = 0;
  for (iLine = iLineStart; iLine <= iLineEnd; iLine++) {

    char *pmsz;
    int cchw;
    int cchm = (int)SendMessage(hwnd,SCI_GETLINE,(WPARAM)iLine,0);

    pmsz = LocalAlloc(LPTR,cchm+1);
    SendMessage(hwnd,SCI_GETLINE,(WPARAM)iLine,(LPARAM)pmsz);
    StrTrimA(pmsz,"\r\n");
    cchTotal += cchm;
    ichlMax = max(ichlMax,cchm);

    cchw = MultiByteToWideChar(uCodePage,0,pmsz,-1,NULL,0) -1;
    if (cchw > 0) {
      UINT col = 0, tabs = iTabWidth;
      pLines[i].pwszLine = LocalAlloc(LPTR,sizeof(WCHAR) * (cchw +1));
      MultiByteToWideChar(uCodePage,0,pmsz,-1,pLines[i].pwszLine,(int)LocalSize(pLines[i].pwszLine)/sizeof(WCHAR));
      pLines[i].pwszSortEntry = pLines[i].pwszLine;
      if (iSortFlags & SORT_COLUMN) {
        while (*(pLines[i].pwszSortEntry)) {
          if (*(pLines[i].pwszSortEntry) == L'\t') {
            if (col + tabs <= iSortColumn) {
              col += tabs;
              tabs = iTabWidth;
              pLines[i].pwszSortEntry = CharNext(pLines[i].pwszSortEntry);
            }
            else
              break;
          }
          else if (col < iSortColumn) {
            col++;
            if (--tabs == 0)
              tabs = iTabWidth;
            pLines[i].pwszSortEntry = CharNext(pLines[i].pwszSortEntry);
          }
          else
            break;
        }
      }
    }
    else {
      pLines[i].pwszLine = StrDup(L"");
      pLines[i].pwszSortEntry = pLines[i].pwszLine;
    }
    LocalFree(pmsz);
    i++;
  }

  if (iSortFlags & SORT_DESCENDING) {
    if (iSortFlags & SORT_LOGICAL && pfnStrCmpLogicalW)
      qsort(pLines,iLineCount,sizeof(SORTLINE),CmpLogicalRev);
    else
      qsort(pLines,iLineCount,sizeof(SORTLINE),CmpStdRev);
  }
  else if (iSortFlags & SORT_SHUFFLE) {
    srand((UINT)GetTickCount());
    for (i = iLineCount-1; i > 0; i--) {
      int j = rand() % i;
      SORTLINE sLine;
      sLine.pwszLine = pLines[i].pwszLine;
      sLine.pwszSortEntry = pLines[i].pwszSortEntry;
      pLines[i] = pLines[j];
      pLines[j].pwszLine = sLine.pwszLine;
      pLines[j].pwszSortEntry = sLine.pwszSortEntry;
    }
  }
  else {
    if (iSortFlags & SORT_LOGICAL && pfnStrCmpLogicalW)
      qsort(pLines,iLineCount,sizeof(SORTLINE),CmpLogical);
    else
      qsort(pLines,iLineCount,sizeof(SORTLINE),CmpStd);
  }

  pmszResult = LocalAlloc(LPTR,cchTotal + 2*iLineCount +1);
  pmszBuf    = LocalAlloc(LPTR,ichlMax +1);

  for (i = 0; i < iLineCount; i++) {
    BOOL bDropLine = FALSE;
    if (pLines[i].pwszLine && ((iSortFlags & SORT_SHUFFLE) || lstrlen(pLines[i].pwszLine))) {
      if (!(iSortFlags & SORT_SHUFFLE)) {
        if (iSortFlags & SORT_MERGEDUP || iSortFlags & SORT_UNIQDUP || iSortFlags & SORT_UNIQUNIQ) {
          if (i < iLineCount-1) {
            if (pfnStrCmp(pLines[i].pwszLine,pLines[i+1].pwszLine) == 0) {
              bLastDup = TRUE;
              bDropLine = (iSortFlags & SORT_MERGEDUP || iSortFlags & SORT_UNIQDUP);
            }
            else {
              bDropLine = (!bLastDup && (iSortFlags & SORT_UNIQUNIQ)) || (bLastDup && (iSortFlags & SORT_UNIQDUP));
              bLastDup = FALSE;
            }
          }
          else {
            bDropLine = (!bLastDup && (iSortFlags & SORT_UNIQUNIQ)) || (bLastDup && (iSortFlags & SORT_UNIQDUP));
            bLastDup = FALSE;
          }
        }
      }
      if (!bDropLine) {
        WideCharToMultiByte(uCodePage,0,pLines[i].pwszLine,-1,pmszBuf,(int)LocalSize(pmszBuf),NULL,NULL);
        StrCatBuffA(pmszResult,pmszBuf,(int)LocalSize(pmszResult));
        StrCatBuffA(pmszResult,mszEOL,(int)LocalSize(pmszResult));
      }
    }
  }

  LocalFree(pmszBuf);

  for (i = 0; i < iLineCount; i++) {
    if (pLines[i].pwszLine)
      LocalFree(pLines[i].pwszLine);
  }
  LocalFree(pLines);

  if (!bIsRectangular) {
    if (iAnchorPos > iCurPos) {
      iCurPos = iSelStart;
      iAnchorPos = iSelStart + lstrlenA(pmszResult);
    }
    else {
      iAnchorPos = iSelStart;
      iCurPos = iSelStart + lstrlenA(pmszResult);
    }
  }

  SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineStart,0),0);
  SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLineEnd+1,0),0);
  SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)lstrlenA(pmszResult),(LPARAM)pmszResult);
  SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

  LocalFree(pmszResult);

  if (!bIsRectangular)
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)iAnchorPos,(LPARAM)iCurPos);

  else {
    int iTargetStart = (int)SendMessage(hwnd,SCI_GETTARGETSTART,0,0);
    int iTargetEnd   = (int)SendMessage(hwnd,SCI_GETTARGETEND,0,0);
    SendMessage(hwnd,SCI_CLEARSELECTIONS,0,0);
    if (iTargetStart != iTargetEnd) {
      iTargetEnd -= lstrlenA(mszEOL);
      if (iRcAnchorLine > iRcCurLine) {
        iCurPos = (int)SendMessage(hwnd,SCI_FINDCOLUMN,
          (WPARAM)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iTargetStart,0),(LPARAM)iRcCurCol);
        iAnchorPos = (int)SendMessage(hwnd,SCI_FINDCOLUMN,
          (WPARAM)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iTargetEnd,0),(LPARAM)iRcAnchorCol);
      }
      else {
        iCurPos = (int)SendMessage(hwnd,SCI_FINDCOLUMN,
          (WPARAM)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iTargetEnd,0),(LPARAM)iRcCurCol);
        iAnchorPos = (int)SendMessage(hwnd,SCI_FINDCOLUMN,
          (WPARAM)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iTargetStart,0),(LPARAM)iRcAnchorCol);
      }
      if (iCurPos != iAnchorPos) {
        SendMessage(hwnd,SCI_SETRECTANGULARSELECTIONCARET,(WPARAM)iCurPos,0);
        SendMessage(hwnd,SCI_SETRECTANGULARSELECTIONANCHOR,(WPARAM)iAnchorPos,0);
      }
      else
        SendMessage(hwnd,SCI_SETSEL,(WPARAM)iTargetStart,(LPARAM)iTargetStart);
    }
    else
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iTargetStart,(LPARAM)iTargetStart);
  }
}


//=============================================================================
//
//  EditJumpTo()
//
void EditJumpTo(HWND hwnd,int iNewLine,int iNewCol)
{
  int iMaxLine = (int)SendMessage(hwnd,SCI_GETLINECOUNT,0,0);

  // Jumpt to end with line set to -1
  if (iNewLine == -1) {
    SendMessage(hwnd,SCI_DOCUMENTEND,0,0);
    return;
  }

  // Line maximum is iMaxLine
  iNewLine = min(iNewLine,iMaxLine);

  // Column minimum is 1
  iNewCol = max(iNewCol,1);

  if (iNewLine > 0 && iNewLine <= iMaxLine && iNewCol > 0)
  {
    int iNewPos  = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iNewLine-1,0);
    int iLineEndPos = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iNewLine-1,0);

    while (iNewCol-1 > SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iNewPos,0))
    {
      if (iNewPos >= iLineEndPos)
        break;

      iNewPos = (int)SendMessage(hwnd,SCI_POSITIONAFTER,(WPARAM)iNewPos,0);
    }

    SendMessage(hwnd,SCI_SETXCARETPOLICY,CARET_SLOP|CARET_STRICT|CARET_EVEN,50);
    SendMessage(hwnd,SCI_SETYCARETPOLICY,CARET_SLOP|CARET_STRICT|CARET_EVEN,5);

    iNewPos = min(iNewPos,iLineEndPos);
    SendMessage(hwnd,SCI_GOTOPOS,(WPARAM)iNewPos,0);
    SendMessage(hwnd,SCI_CHOOSECARETX,0,0);

    SendMessage(hwnd,SCI_SETXCARETPOLICY,CARET_SLOP|CARET_EVEN,50);
    SendMessage(hwnd,SCI_SETYCARETPOLICY,CARET_EVEN,0);
  }
}


//=============================================================================
//
//  EditSelectEx()
//
void EditSelectEx(HWND hwnd,int iAnchorPos,int iCurrentPos)
{
  SendMessage(hwnd,SCI_SETXCARETPOLICY,CARET_SLOP|CARET_STRICT|CARET_EVEN,50);
  SendMessage(hwnd,SCI_SETYCARETPOLICY,CARET_SLOP|CARET_STRICT|CARET_EVEN,5);
  SendMessage(hwnd,SCI_SETSEL,iAnchorPos,iCurrentPos);
  SendMessage(hwnd,SCI_SETXCARETPOLICY,CARET_SLOP|CARET_EVEN,50);
  SendMessage(hwnd,SCI_SETYCARETPOLICY,CARET_EVEN,0);
}


//=============================================================================
//
//  EditFixPositions()
//
void EditFixPositions(HWND hwnd)
{
  int iMaxPos = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  int iCurrentPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurrentPos > 0 && iCurrentPos < iMaxPos) {
    int iNewPos = (int)SendMessage(hwnd,SCI_POSITIONAFTER,(WPARAM)
                    (int)SendMessage(hwnd,SCI_POSITIONBEFORE,(WPARAM)iCurrentPos,0),0);
    if (iNewPos != iCurrentPos) {
      SendMessage(hwnd,SCI_SETCURRENTPOS,(WPARAM)iNewPos,0);
      iCurrentPos = iNewPos;
    }
  }

  if (iAnchorPos != iCurrentPos && iAnchorPos > 0 && iAnchorPos < iMaxPos) {
    int iNewPos = (int)SendMessage(hwnd,SCI_POSITIONAFTER,(WPARAM)
                    (int)SendMessage(hwnd,SCI_POSITIONBEFORE,(WPARAM)iAnchorPos,0),0);
    if (iNewPos != iAnchorPos)
      SendMessage(hwnd,SCI_SETANCHOR,(WPARAM)iNewPos,0);
  }
}


//=============================================================================
//
//  EditEnsureSelectionVisible()
//
void EditEnsureSelectionVisible(HWND hwnd)
{
  int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
  int iCurrentPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  SendMessage(hwnd,SCI_ENSUREVISIBLE,
    (WPARAM)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iAnchorPos,0),0);
  if (iAnchorPos != iCurrentPos) {
    SendMessage(hwnd,SCI_ENSUREVISIBLE,
      (WPARAM)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iCurrentPos,0),0);
  }
  EditSelectEx(hwnd,iAnchorPos,iCurrentPos);
}


//=============================================================================
//
//  EditHiliteSameWord()
//
//  双击选词后，把全文档与选区相同的词用 indicator 涂出来。
//
//  不限格式：不碰任何 lexer，纯按「词」的边界判断，所以对纯文本、
//  二进制、日志、代码都一视同仁。选区不是一个完整词（比如选了半个词、
//  或跨行）就只清除，不多涂。
//
//  用 indicator #2：Scintilla 的 #0/#1 被默认值占着（INDIC_SQUIGGLE /
//  INDIC_TT），项目自己一个都没配置过，取 #2 最安全。
//
/* 同词高亮的总开关（Notepad2.c 里的设置项） */
extern BOOL bHiliteWord;

#define FMT_WORD_INDICATOR  2
#define WORD_MAX_LEN        128

void EditHiliteSameWord(HWND hwnd)
{
  int iStart, iEnd, iWordStart, iWordEnd, cbLen, iPos;
  char szWord[WORD_MAX_LEN + 4];
  /* 关掉功能时清干净就走 */
  if (!bHiliteWord) {
    SendMessage(hwnd,SCI_SETINDICATORCURRENT,FMT_WORD_INDICATOR,0);
    SendMessage(hwnd,SCI_INDICATORCLEARRANGE,0,
                (LPARAM)SendMessage(hwnd,SCI_GETLENGTH,0,0));
    return;
  }

  iStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  iEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

  /* 只处理单选区：矩形/多选区时词的概念不明确，直接清除 */
  if (iStart >= iEnd ||
      SendMessage(hwnd,SCI_GETSELECTIONS,0,0) > 1 ||
      SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0) == SC_SEL_RECTANGLE) {
    SendMessage(hwnd,SCI_SETINDICATORCURRENT,FMT_WORD_INDICATOR,0);
    SendMessage(hwnd,SCI_INDICATORCLEARRANGE,0,
                (LPARAM)SendMessage(hwnd,SCI_GETLENGTH,0,0));
    return;
  }

  cbLen = iEnd - iStart;
  if (cbLen <= 0 || cbLen > WORD_MAX_LEN) {
    SendMessage(hwnd,SCI_SETINDICATORCURRENT,FMT_WORD_INDICATOR,0);
    SendMessage(hwnd,SCI_INDICATORCLEARRANGE,0,
                (LPARAM)SendMessage(hwnd,SCI_GETLENGTH,0,0));
    return;
  }

  /* 选区必须恰好是一个完整的词：往前扩到词首、往后扩到词尾，
     边界必须正好落在选区两端，否则就是选了半个词或跨了词。 */
  /* 选区必须恰好是一个完整的词。
     注意 Scintilla 的语义：WORDENDPOSITION(pos) 是「从 pos 往后找到词尾」，
     WORDSTARTPOSITION(pos) 是「从 pos 往前找到词首」，两者都以 pos 自身为基准。
     所以对选区 [iStart, iEnd) 要拿 iStart 求词尾、拿 iEnd-1 求词首，
     两头都正好落在选区边界上才算完整选中一个词。 */
  iWordStart = (int)SendMessage(hwnd,SCI_WORDSTARTPOSITION,(WPARAM)(iEnd - 1),0);
  iWordEnd   = (int)SendMessage(hwnd,SCI_WORDENDPOSITION,(WPARAM)iStart,0);
  if (iWordStart != iStart || iWordEnd != iEnd) {
    SendMessage(hwnd,SCI_SETINDICATORCURRENT,FMT_WORD_INDICATOR,0);
    SendMessage(hwnd,SCI_INDICATORCLEARRANGE,0,
                (LPARAM)SendMessage(hwnd,SCI_GETLENGTH,0,0));
    return;
  }

  /* 取出词内容。逐字取，避免为了一个词分配一块缓冲区 */
  {
    struct TextRange tr;
    tr.chrg.cpMin = iStart;
    tr.chrg.cpMax = iEnd;
    tr.lpstrText  = szWord;
    if (SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr) <= 0)
      return;
  }
  szWord[cbLen] = '\0';

  /* 配置一次 indicator：淡黄底、半透明，像常见编辑器的同词高亮 */
  SendMessage(hwnd,SCI_INDICSETSTYLE,FMT_WORD_INDICATOR,INDIC_ROUNDBOX);
  SendMessage(hwnd,SCI_INDICSETFORE,FMT_WORD_INDICATOR,(LPARAM)RGB(255,200,0));
  SendMessage(hwnd,SCI_INDICSETALPHA,FMT_WORD_INDICATOR,120);
  SendMessage(hwnd,SCI_INDICSETUNDER,FMT_WORD_INDICATOR,1);

  /* 先清后涂：清除整篇是 O(文档长)，但只有一条消息，比逐段快。
     SETINDICATORVALUE 不能省：DecorationFillRange 用的是"当前值"，
     默认 0，不设成非 0 的话 FILLRANGE 写进去也是 0，等于没涂。 */
  SendMessage(hwnd,SCI_SETINDICATORCURRENT,FMT_WORD_INDICATOR,0);
  SendMessage(hwnd,SCI_SETINDICATORVALUE,1,0);
  SendMessage(hwnd,SCI_INDICATORCLEARRANGE,0,
              (LPARAM)SendMessage(hwnd,SCI_GETLENGTH,0,0));

  /* 全文搜索同词。用 Scintilla 自己的 target 搜索，天然支持
     正则开关与大小写设置；这里用整词匹配（\b 由前后非词字符保证）。 */
  iPos = 0;
  while (iPos < (int)SendMessage(hwnd,SCI_GETLENGTH,0,0)) {
    struct TextToFind ttf;
    int iFound;

    ttf.chrg.cpMin = iPos;
    ttf.chrg.cpMax = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
    ttf.lpstrText  = szWord;

    iFound = (int)SendMessage(hwnd,SCI_FINDTEXT,0,(LPARAM)&ttf);
    if (iFound < 0)
      break;

    /* 确认是整词：用 Scintilla 自己的词边界判断，别自己维护一份
       词字符表（用户可以通过 SCI_SETWORDCHARS 改）。 */
    {
      int iPrevEnd, iNextEnd;

      iPrevEnd = (int)SendMessage(hwnd,SCI_WORDENDPOSITION,(WPARAM)(iFound - 1),0);
      iNextEnd = (int)SendMessage(hwnd,SCI_WORDENDPOSITION,(WPARAM)(iFound + cbLen),0);

      /* iFound-1 处的词尾必须正好落在 iFound（说明前一个字符不是词字符），
         iFound+cbLen 处必须还能往后扩（说明后一个字符也不是词字符）。 */
      if (iPrevEnd == iFound && iNextEnd > iFound + cbLen)
        SendMessage(hwnd,SCI_INDICATORFILLRANGE,(WPARAM)iFound,(LPARAM)cbLen);
    }

    iPos = iFound + cbLen;
  }
}


//=============================================================================
//
//  EditGetExcerpt()
//
void EditGetExcerpt(HWND hwnd,LPWSTR lpszExcerpt,DWORD cchExcerpt)
{
  WCHAR tch[256] = L"";
  WCHAR *p;
  DWORD cch = 0;
  UINT cpEdit;
  struct TextRange tr;
  char*  pszText;
  LPWSTR pszTextW;

  int iCurPos    = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  if (iCurPos == iAnchorPos || SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {
    lstrcpy(lpszExcerpt,L"");
    return;
  }

  /*if (iCurPos != iAnchorPos && SC_SEL_RECTANGLE != SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {*/

    tr.chrg.cpMin = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
    tr.chrg.cpMax = min((int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0),(LONG)(tr.chrg.cpMin + COUNTOF(tch)));
  /*}
  else {

    int iLine = SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iCurPos,0);
    tr.chrg.cpMin = SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
    tr.chrg.cpMax = min(SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)iLine,0),(LONG)(tr.chrg.cpMin + COUNTOF(tch)));
  }*/

  tr.chrg.cpMax = min((int)SendMessage(hwnd,SCI_GETLENGTH,0,0),tr.chrg.cpMax);

  pszText  = LocalAlloc(LPTR,(tr.chrg.cpMax - tr.chrg.cpMin)+2);
  pszTextW = LocalAlloc(LPTR,((tr.chrg.cpMax - tr.chrg.cpMin)*2)+2);

  if (pszText && pszTextW) {

    tr.lpstrText = pszText;
    SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr);
    cpEdit = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);
    MultiByteToWideChar(cpEdit,0,pszText,tr.chrg.cpMax - tr.chrg.cpMin,pszTextW,(int)GlobalSize(pszTextW)/sizeof(WCHAR));

    for (p = pszTextW; *p && cch < COUNTOF(tch)-1; p++) {
      if (*p == L'\r' || *p == L'\n' || *p == L'\t' || *p == L' ') {
        tch[cch++] = L' ';
        while (*(p+1) == L'\r' || *(p+1) == L'\n' || *(p+1) == L'\t' || *(p+1) == L' ')
          p++;
      }
      else
        tch[cch++] = *p;
    }
    tch[cch++] = L'\0';
    StrTrim(tch,L" ");
  }

  if (cch == 1)
    lstrcpy(tch,L" ... ");

  if (cch > cchExcerpt) {
    tch[cchExcerpt-2] = L'.';
    tch[cchExcerpt-3] = L'.';
    tch[cchExcerpt-4] = L'.';
  }
  StrCpyN(lpszExcerpt,tch,cchExcerpt);

  if (pszText)
    LocalFree(pszText);
  if (pszTextW)
    LocalFree(pszTextW);
}


// Remembered across find/replace dialogs for the session.
static BOOL bFindMarkAll = FALSE;

// Builds a search query from the dialog controls without touching *lpefr.
static BOOL FindDlg_GetQuery(HWND hwnd,LPEDITFINDREPLACE lpefr,LPEDITFINDREPLACE q)
{
  UINT cp = (UINT)SendMessage(lpefr->hwnd,SCI_GETCODEPAGE,0,0);
  CopyMemory(q,lpefr,sizeof(EDITFINDREPLACE));
  if (!GetDlgItemTextA2W(cp,hwnd,IDC_FINDTEXT,q->szFind,COUNTOF(q->szFind)))
    return FALSE;
  q->fuFlags = 0;
  if (IsDlgButtonChecked(hwnd,IDC_FINDCASE) == BST_CHECKED)
    q->fuFlags |= SCFIND_MATCHCASE;
  if (IsDlgButtonChecked(hwnd,IDC_FINDWORD) == BST_CHECKED)
    q->fuFlags |= SCFIND_WHOLEWORD;
  if (IsDlgButtonChecked(hwnd,IDC_FINDSTART) == BST_CHECKED)
    q->fuFlags |= SCFIND_WORDSTART;
  if (IsDlgButtonChecked(hwnd,IDC_FINDREGEXP) == BST_CHECKED)
    q->fuFlags |= SCFIND_REGEXP | SCFIND_POSIX;
  q->bTransformBS = (IsDlgButtonChecked(hwnd,IDC_FINDTRANSFORMBS) == BST_CHECKED);
  return TRUE;
}

static void FindDlg_ShowCount(HWND hwnd,LPEDITFINDREPLACE q,BOOL bMark)
{
  WCHAR tch[128] = L"";
  WCHAR tchNum[32], tchPos[32];
  int iCur = 0;
  int n;

  if (bPlainTextMode) {
    GetString(IDS_PLAINTEXT_COUNT,tch,COUNTOF(tch));
    SetDlgItemText(hwnd,IDC_FINDCOUNTTEXT,tch);
    return;
  }

  n = EditCountMatchesEx(q->hwnd,q,bMark,&iCur);
  if (n > 0) {
    wsprintf(tchNum,L"%i",n);
    FormatNumberStr(tchNum);
    if (iCur > 0) {
      wsprintf(tchPos,L"%i",iCur);
      FormatNumberStr(tchPos);
      FormatString(tch,COUNTOF(tch),IDS_SI_FINDPOS,tchPos,tchNum);
    }
    else
      FormatString(tch,COUNTOF(tch),IDS_SI_FINDCOUNT,tchNum);
  }
  else if (n == 0)
    GetString(IDS_SI_FINDNONE,tch,COUNTOF(tch));
  SetDlgItemText(hwnd,IDC_FINDCOUNTTEXT,tch);
}

static void FindDlg_Recount(HWND hwnd)
{
  EDITFINDREPLACE q;
  LPEDITFINDREPLACE lpefr = (LPEDITFINDREPLACE)GetWindowLongPtr(hwnd,DWLP_USER);
  if (!lpefr)
    return;
  if (FindDlg_GetQuery(hwnd,lpefr,&q))
    FindDlg_ShowCount(hwnd,&q,bFindMarkAll);
  else {
    EditClearFindMarks(lpefr->hwnd);
    SetDlgItemText(hwnd,IDC_FINDCOUNTTEXT,L"");
  }
}


//=============================================================================
//
//  EditFindReplaceDlgProcW()
//
INT_PTR CALLBACK EditFindReplaceDlgProcW(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{

  LPEDITFINDREPLACE lpefr;
  int i;
  WCHAR tch[512+32];
  BOOL bCloseDlg;
  BOOL bIsFindDlg;

  static UINT uCPEdit;

  if (umsg == WM_COMMAND && (docBusy || docFailed)) return TRUE;

  switch(umsg)
  {

    case WM_INITDIALOG:
      {
        int cchSelection;
        char *lpszSelection;
        char *lpsz;

        WCHAR tch[128];
        HMENU hmenu;

        SetWindowLongPtr(hwnd,DWLP_USER,(LONG_PTR)lParam);
        lpefr = (LPEDITFINDREPLACE)lParam;

        // Get the current code page for Unicode conversion
        uCPEdit = (UINT)SendMessage(lpefr->hwnd,SCI_GETCODEPAGE,0,0);

        // Load MRUs
        for (i = 0; i < MRU_Enum(mruFind,0,NULL,0); i++) {
          MRU_Enum(mruFind,i,tch,COUNTOF(tch));
          SendDlgItemMessage(hwnd,IDC_FINDTEXT,CB_ADDSTRING,0,(LPARAM)tch);
        }
        for (i = 0; i < MRU_Enum(mruReplace,0,NULL,0); i++) {
          MRU_Enum(mruReplace,i,tch,COUNTOF(tch));
          SendDlgItemMessage(hwnd,IDC_REPLACETEXT,CB_ADDSTRING,0,(LPARAM)tch);
        }

        if (!bSwitchedFindReplace) {
          cchSelection = (int)SendMessage(lpefr->hwnd,SCI_GETSELECTIONEND,0,0) -
                         (int)SendMessage(lpefr->hwnd,SCI_GETSELECTIONSTART,0,0);

          if (cchSelection <= 500)
          {
            cchSelection = (int)SendMessage(lpefr->hwnd,SCI_GETSELTEXT,0,0);
            lpszSelection = GlobalAlloc(GPTR,cchSelection+2);
            SendMessage(lpefr->hwnd,SCI_GETSELTEXT,0,(LPARAM)lpszSelection);

            // Check lpszSelection and truncate bad chars
            lpsz = StrChrA(lpszSelection,13);
            if (lpsz) *lpsz = '\0';

            lpsz = StrChrA(lpszSelection,10);
            if (lpsz) *lpsz = '\0';

            lpsz = StrChrA(lpszSelection,9);
            if (lpsz) *lpsz = '\0';

            SetDlgItemTextA2W(uCPEdit,hwnd,IDC_FINDTEXT,lpszSelection);
            GlobalFree(lpszSelection);
          }
        }

        SendDlgItemMessage(hwnd,IDC_FINDTEXT,CB_LIMITTEXT,500,0);
        SendDlgItemMessage(hwnd,IDC_FINDTEXT,CB_SETEXTENDEDUI,TRUE,0);

        if (!GetWindowTextLengthW(GetDlgItem(hwnd,IDC_FINDTEXT)))
          SetDlgItemTextA2W(CP_UTF8,hwnd,IDC_FINDTEXT,lpefr->szFindUTF8);

        if (GetDlgItem(hwnd,IDC_REPLACETEXT))
        {
          SendDlgItemMessage(hwnd,IDC_REPLACETEXT,CB_LIMITTEXT,500,0);
          SendDlgItemMessage(hwnd,IDC_REPLACETEXT,CB_SETEXTENDEDUI,TRUE,0);
          SetDlgItemTextA2W(CP_UTF8,hwnd,IDC_REPLACETEXT,lpefr->szReplaceUTF8);
        }

        if (lpefr->fuFlags & SCFIND_MATCHCASE)
          CheckDlgButton(hwnd,IDC_FINDCASE,BST_CHECKED);

        if (lpefr->fuFlags & SCFIND_WHOLEWORD)
          CheckDlgButton(hwnd,IDC_FINDWORD,BST_CHECKED);

        if (lpefr->fuFlags & SCFIND_WORDSTART)
          CheckDlgButton(hwnd,IDC_FINDSTART,BST_CHECKED);

        if (lpefr->fuFlags & SCFIND_REGEXP)
          CheckDlgButton(hwnd,IDC_FINDREGEXP,BST_CHECKED);

        if (lpefr->bTransformBS)
          CheckDlgButton(hwnd,IDC_FINDTRANSFORMBS,BST_CHECKED);

        if (lpefr->bNoFindWrap)
          CheckDlgButton(hwnd,IDC_NOWRAP,BST_CHECKED);

        if (bFindMarkAll) {
          CheckDlgButton(hwnd,IDC_FINDMARKALL,BST_CHECKED);
          PostMessage(hwnd,WM_COMMAND,MAKELONG(IDC_FINDMARKALL,BN_CLICKED),0);
        }

        if (GetDlgItem(hwnd,IDC_REPLACE)) {
          if (bSwitchedFindReplace) {
            if (lpefr->bFindClose)
              CheckDlgButton(hwnd,IDC_FINDCLOSE,BST_CHECKED);
          }
          else {
            if (lpefr->bReplaceClose)
              CheckDlgButton(hwnd,IDC_FINDCLOSE,BST_CHECKED);
          }
        }
        else {
          if (bSwitchedFindReplace) {
            if (lpefr->bReplaceClose)
              CheckDlgButton(hwnd,IDC_FINDCLOSE,BST_CHECKED);
          }
          else {
            if (lpefr->bFindClose)
              CheckDlgButton(hwnd,IDC_FINDCLOSE,BST_CHECKED);
          }
        }

        if (!bSwitchedFindReplace) {
          if (xFindReplaceDlg == 0 || yFindReplaceDlg == 0)
            CenterDlgInParent(hwnd);
          else
            SetDlgPos(hwnd,xFindReplaceDlg,yFindReplaceDlg);
        }

        else {
          SetDlgPos(hwnd,xFindReplaceDlgSave,yFindReplaceDlgSave);
          bSwitchedFindReplace = FALSE;
          CopyMemory(lpefr,&efrSave,sizeof(EDITFINDREPLACE));
        }

        hmenu = GetSystemMenu(hwnd,FALSE);
        GetString(SC_SAVEPOS,tch,COUNTOF(tch));
        InsertMenu(hmenu,0,MF_BYPOSITION|MF_STRING|MF_ENABLED,SC_SAVEPOS,tch);
        GetString(SC_RESETPOS,tch,COUNTOF(tch));
        InsertMenu(hmenu,1,MF_BYPOSITION|MF_STRING|MF_ENABLED,SC_RESETPOS,tch);
        InsertMenu(hmenu,2,MF_BYPOSITION|MF_SEPARATOR,0,NULL);
      }
      return TRUE;


    case WM_COMMAND:

      switch(LOWORD(wParam))
      {

        case IDC_FINDTEXT:
        case IDC_REPLACETEXT:
          {
            BOOL bEnable = (GetWindowTextLengthW(GetDlgItem(hwnd,IDC_FINDTEXT)) ||
                            CB_ERR != SendDlgItemMessage(hwnd,IDC_FINDTEXT,CB_GETCURSEL,0,0));

            EnableWindow(GetDlgItem(hwnd,IDOK),bEnable);
            EnableWindow(GetDlgItem(hwnd,IDC_FINDPREV),bEnable);
            EnableWindow(GetDlgItem(hwnd,IDC_REPLACE),bEnable);
            EnableWindow(GetDlgItem(hwnd,IDC_REPLACEALL),bEnable);
            EnableWindow(GetDlgItem(hwnd,IDC_REPLACEINSEL),bEnable);

            EnableWindow(GetDlgItem(hwnd,IDC_FINDCOUNT),bEnable);

            if (HIWORD(wParam) == CBN_CLOSEUP) {
              LONG lSelEnd;
              SendDlgItemMessage(hwnd,LOWORD(wParam),CB_GETEDITSEL,0,(LPARAM)&lSelEnd);
              SendDlgItemMessage(hwnd,LOWORD(wParam),CB_SETEDITSEL,0,MAKELPARAM(lSelEnd,lSelEnd));
            }

            // The old count no longer matches the search text.
            if (LOWORD(wParam) == IDC_FINDTEXT &&
                (HIWORD(wParam) == CBN_EDITCHANGE || HIWORD(wParam) == CBN_SELCHANGE)) {
              if (bFindMarkAll)
                PostMessage(hwnd,WM_COMMAND,MAKELONG(IDC_FINDMARKALL,BN_CLICKED),0);
              else
                SetDlgItemText(hwnd,IDC_FINDCOUNTTEXT,L"");
            }
          }
          break;

        case IDC_FINDREGEXP:
        case IDC_FINDTRANSFORMBS:
        case IDC_FINDCASE:
        case IDC_FINDWORD:
        case IDC_FINDSTART:
          if (LOWORD(wParam) == IDC_FINDREGEXP &&
              IsDlgButtonChecked(hwnd,IDC_FINDREGEXP) == BST_CHECKED)
            CheckDlgButton(hwnd,IDC_FINDTRANSFORMBS,BST_UNCHECKED);
          if (LOWORD(wParam) == IDC_FINDTRANSFORMBS &&
              IsDlgButtonChecked(hwnd,IDC_FINDTRANSFORMBS) == BST_CHECKED)
            CheckDlgButton(hwnd,IDC_FINDREGEXP,BST_UNCHECKED);
          if (bFindMarkAll)
            FindDlg_Recount(hwnd);
          else
            SetDlgItemText(hwnd,IDC_FINDCOUNTTEXT,L"");
          break;

        case IDC_FINDCOUNT:
          {
            EDITFINDREPLACE q;
            lpefr = (LPEDITFINDREPLACE)GetWindowLongPtr(hwnd,DWLP_USER);
            if (FindDlg_GetQuery(hwnd,lpefr,&q))
              FindDlg_ShowCount(hwnd,&q,bFindMarkAll);
          }
          break;

        case IDC_FINDMARKALL:
          bFindMarkAll = (IsDlgButtonChecked(hwnd,IDC_FINDMARKALL) == BST_CHECKED);
          FindDlg_Recount(hwnd);
          if (!bFindMarkAll) {
            lpefr = (LPEDITFINDREPLACE)GetWindowLongPtr(hwnd,DWLP_USER);
            EditClearFindMarks(lpefr->hwnd);
          }
          break;

        case IDOK:
        case IDC_FINDPREV:
        case IDC_REPLACE:
        case IDC_REPLACEALL:
        case IDC_REPLACEINSEL:
        case IDACC_SELTONEXT:
        case IDACC_SELTOPREV:
        case IDMSG_SWITCHTOFIND:
        case IDMSG_SWITCHTOREPLACE:

          lpefr = (LPEDITFINDREPLACE)GetWindowLongPtr(hwnd,DWLP_USER);

          bIsFindDlg = (GetDlgItem(hwnd,IDC_REPLACE) == NULL);

          if ((bIsFindDlg && LOWORD(wParam) == IDMSG_SWITCHTOREPLACE ||
              !bIsFindDlg && LOWORD(wParam) == IDMSG_SWITCHTOFIND)) {
            GetDlgPos(hwnd,&xFindReplaceDlgSave,&yFindReplaceDlgSave);
            bSwitchedFindReplace = TRUE;
            CopyMemory(&efrSave,lpefr,sizeof(EDITFINDREPLACE));
          }

          // Get current code page for Unicode conversion
          uCPEdit = (UINT)SendMessage(lpefr->hwnd,SCI_GETCODEPAGE,0,0);
          cpLastFind = uCPEdit;

          if (!bSwitchedFindReplace &&
              !GetDlgItemTextA2W(uCPEdit,hwnd,IDC_FINDTEXT,lpefr->szFind,COUNTOF(lpefr->szFind))) {

            EnableWindow(GetDlgItem(hwnd,IDOK),FALSE);
            EnableWindow(GetDlgItem(hwnd,IDC_FINDPREV),FALSE);
            EnableWindow(GetDlgItem(hwnd,IDC_REPLACE),FALSE);
            EnableWindow(GetDlgItem(hwnd,IDC_REPLACEALL),FALSE);
            EnableWindow(GetDlgItem(hwnd,IDC_REPLACEINSEL),FALSE);
            return TRUE;
          }

          if (GetDlgItem(hwnd,IDC_REPLACETEXT))
            GetDlgItemTextA2W(uCPEdit,hwnd,IDC_REPLACETEXT,lpefr->szReplace,COUNTOF(lpefr->szReplace));

          lpefr->fuFlags = 0;

          if (IsDlgButtonChecked(hwnd,IDC_FINDCASE) == BST_CHECKED)
            lpefr->fuFlags |= SCFIND_MATCHCASE;

          if (IsDlgButtonChecked(hwnd,IDC_FINDWORD) == BST_CHECKED)
            lpefr->fuFlags |= SCFIND_WHOLEWORD;

          if (IsDlgButtonChecked(hwnd,IDC_FINDSTART) == BST_CHECKED)
            lpefr->fuFlags |= SCFIND_WORDSTART;

          if (IsDlgButtonChecked(hwnd,IDC_FINDREGEXP) == BST_CHECKED)
            lpefr->fuFlags |= SCFIND_REGEXP | SCFIND_POSIX;

          lpefr->bTransformBS =
            (IsDlgButtonChecked(hwnd,IDC_FINDTRANSFORMBS) == BST_CHECKED) ? TRUE : FALSE;

          lpefr->bNoFindWrap = (IsDlgButtonChecked(hwnd,IDC_NOWRAP) == BST_CHECKED) ? TRUE : FALSE;

          if (bIsFindDlg) {
            lpefr->bFindClose = (IsDlgButtonChecked(hwnd,IDC_FINDCLOSE) == BST_CHECKED) ? TRUE : FALSE;
          }
          else {
            lpefr->bReplaceClose = (IsDlgButtonChecked(hwnd,IDC_FINDCLOSE) == BST_CHECKED) ? TRUE : FALSE;
          }

          if (!bSwitchedFindReplace) {
            // Save MRUs
            if (lstrlenA(lpefr->szFind)) {
              if (GetDlgItemTextA2W(CP_UTF8,hwnd,IDC_FINDTEXT,lpefr->szFindUTF8,COUNTOF(lpefr->szFindUTF8))) {
                GetDlgItemText(hwnd,IDC_FINDTEXT,tch,COUNTOF(tch));
                MRU_Add(mruFind,tch);
              }
            }
            if (lstrlenA(lpefr->szReplace)) {
              if (GetDlgItemTextA2W(CP_UTF8,hwnd,IDC_REPLACETEXT,lpefr->szReplaceUTF8,COUNTOF(lpefr->szReplaceUTF8))) {
                GetDlgItemText(hwnd,IDC_REPLACETEXT,tch,COUNTOF(tch));
                MRU_Add(mruReplace,tch);
              }
            }
            else
              lstrcpyA(lpefr->szReplaceUTF8,"");
          }
          else {
            GetDlgItemTextA2W(CP_UTF8,hwnd,IDC_FINDTEXT,lpefr->szFindUTF8,COUNTOF(lpefr->szFindUTF8));
            if (!GetDlgItemTextA2W(CP_UTF8,hwnd,IDC_REPLACETEXT,lpefr->szReplaceUTF8,COUNTOF(lpefr->szReplaceUTF8)))
              lstrcpyA(lpefr->szReplaceUTF8,"");
          }

          if (bIsFindDlg) {
            bCloseDlg = lpefr->bFindClose;
          }
          else {
            if (LOWORD(wParam) == IDOK)
              bCloseDlg = FALSE;
            else
              bCloseDlg = lpefr->bReplaceClose;
          }

          // Reload MRUs
          SendDlgItemMessage(hwnd,IDC_FINDTEXT,CB_RESETCONTENT,0,0);
          SendDlgItemMessage(hwnd,IDC_REPLACETEXT,CB_RESETCONTENT,0,0);

          for (i = 0; i < MRU_Enum(mruFind,0,NULL,0); i++) {
            MRU_Enum(mruFind,i,tch,COUNTOF(tch));
            SendDlgItemMessage(hwnd,IDC_FINDTEXT,CB_ADDSTRING,0,(LPARAM)tch);
          }
          for (i = 0; i < MRU_Enum(mruReplace,0,NULL,0); i++) {
            MRU_Enum(mruReplace,i,tch,COUNTOF(tch));
            SendDlgItemMessage(hwnd,IDC_REPLACETEXT,CB_ADDSTRING,0,(LPARAM)tch);
          }

          SetDlgItemTextA2W(CP_UTF8,hwnd,IDC_FINDTEXT,lpefr->szFindUTF8);
          SetDlgItemTextA2W(CP_UTF8,hwnd,IDC_REPLACETEXT,lpefr->szReplaceUTF8);

          if (!bSwitchedFindReplace)
            SendMessage(hwnd,WM_NEXTDLGCTL,(WPARAM)(GetFocus()),1);

          if (bCloseDlg) {
            //EndDialog(hwnd,LOWORD(wParam));
            DestroyWindow(hwnd);
            hDlgFindReplace = NULL;
          }

          switch (LOWORD(wParam))
          {
            case IDOK: // find next
            case IDACC_SELTONEXT:
              if (!bIsFindDlg)
                bReplaceInitialized = TRUE;
              EditFindNext(lpefr->hwnd,lpefr,LOWORD(wParam)==IDACC_SELTONEXT||HIBYTE(GetKeyState(VK_SHIFT)));
              break;

            case IDC_FINDPREV: // find previous
            case IDACC_SELTOPREV:
              if (!bIsFindDlg)
                bReplaceInitialized = TRUE;
              EditFindPrev(lpefr->hwnd,lpefr,LOWORD(wParam)==IDACC_SELTOPREV||HIBYTE(GetKeyState(VK_SHIFT)));
              break;

            case IDC_REPLACE:
              bReplaceInitialized = TRUE;
              EditReplace(lpefr->hwnd,lpefr);
              break;

            case IDC_REPLACEALL:
              bReplaceInitialized = TRUE;
              EditReplaceAll(lpefr->hwnd,lpefr,TRUE);
              break;

            case IDC_REPLACEINSEL:
              bReplaceInitialized = TRUE;
              EditReplaceAllInSelection(lpefr->hwnd,lpefr,TRUE);
              break;
          }

          if (!bCloseDlg && IsWindow(hwnd) &&
              (LOWORD(wParam) == IDC_REPLACE || LOWORD(wParam) == IDC_REPLACEALL ||
               LOWORD(wParam) == IDC_REPLACEINSEL)) {
            if (bFindMarkAll)
              FindDlg_Recount(hwnd);
            else
              SetDlgItemText(hwnd,IDC_FINDCOUNTTEXT,L"");
          }
          else if (!bCloseDlg && IsWindow(hwnd) &&
                   (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDC_FINDPREV ||
                    LOWORD(wParam) == IDACC_SELTONEXT || LOWORD(wParam) == IDACC_SELTOPREV))
            FindDlg_ShowCount(hwnd,lpefr,bFindMarkAll);
          break;


        case IDCANCEL:
          //EndDialog(hwnd,IDCANCEL);
          DestroyWindow(hwnd);
          break;

        case IDACC_FIND:
          SendMessage(GetParent(hwnd),WM_COMMAND,MAKELONG(IDM_EDIT_FIND,1),0);
          break;

        case IDACC_REPLACE:
          SendMessage(GetParent(hwnd),WM_COMMAND,MAKELONG(IDM_EDIT_REPLACE,1),0);
          break;

        case IDACC_SAVEPOS:
          GetDlgPos(hwnd,&xFindReplaceDlg,&yFindReplaceDlg);
          break;

        case IDACC_RESETPOS:
          CenterDlgInParent(hwnd);
          xFindReplaceDlg = yFindReplaceDlg = 0;
          break;

        case IDACC_FINDNEXT:
          SendMessage(hwnd,WM_COMMAND,MAKELONG(IDOK,1),0);
          break;

        case IDACC_FINDPREV:
          SendMessage(hwnd,WM_COMMAND,MAKELONG(IDC_FINDPREV,1),0);
          break;

        case IDACC_REPLACENEXT:
          if (GetDlgItem(hwnd,IDC_REPLACE) != NULL)
            SendMessage(hwnd,WM_COMMAND,MAKELONG(IDC_REPLACE,1),0);
          break;

        case IDACC_SAVEFIND:
          SendMessage(hwndMain,WM_COMMAND,MAKELONG(IDM_EDIT_SAVEFIND,1),0);
          lpefr = (LPEDITFINDREPLACE)GetWindowLongPtr(hwnd,DWLP_USER);
          SetDlgItemTextA2W(CP_UTF8,hwnd,IDC_FINDTEXT,lpefr->szFindUTF8);
          CheckDlgButton(hwnd,IDC_FINDREGEXP,BST_UNCHECKED);
          CheckDlgButton(hwnd,IDC_FINDTRANSFORMBS,BST_UNCHECKED);
          PostMessage(hwnd,WM_NEXTDLGCTL,(WPARAM)(GetDlgItem(hwnd,IDC_FINDTEXT)),1);
          break;

      }

      return TRUE;


    case WM_DESTROY:
      lpefr = (LPEDITFINDREPLACE)GetWindowLongPtr(hwnd,DWLP_USER);
      if (lpefr && IsWindow(lpefr->hwnd))
        EditClearFindMarks(lpefr->hwnd);
      return FALSE;


    case WM_SYSCOMMAND:
      if (wParam == SC_SAVEPOS){
        PostMessage(hwnd,WM_COMMAND,MAKELONG(IDACC_SAVEPOS,0),0);
        return TRUE;
      }
      else if (wParam == SC_RESETPOS){
        PostMessage(hwnd,WM_COMMAND,MAKELONG(IDACC_RESETPOS,0),0);
        return TRUE;
      }
      else
        return FALSE;


    case WM_NOTIFY:
      {
        LPNMHDR pnmhdr = (LPNMHDR)lParam;
        switch (pnmhdr->code) {

          case NM_CLICK:
          case NM_RETURN:
            if (pnmhdr->idFrom == IDC_TOGGLEFINDREPLACE) {
              if (GetDlgItem(hwnd,IDC_REPLACE))
                SendMessage(GetParent(hwnd),WM_COMMAND,MAKELONG(IDM_EDIT_FIND,1),0);
              else
                SendMessage(GetParent(hwnd),WM_COMMAND,MAKELONG(IDM_EDIT_REPLACE,1),0);
            }
            break;
        }
      }
      break;

  }

  return FALSE;

}


//=============================================================================
//
//  EditFindReplaceDlg()
//
HWND EditFindReplaceDlg(HWND hwnd,LPCEDITFINDREPLACE lpefr,BOOL bReplace)
{

  HWND hDlg;

  lpefr->hwnd = hwnd;

  hDlg = CreateThemedDialogParam(g_hInstance,
            (bReplace) ? MAKEINTRESOURCEW(IDD_REPLACE) : MAKEINTRESOURCEW(IDD_FIND),
            GetParent(hwnd),
            EditFindReplaceDlgProcW,
            (LPARAM) lpefr);

  ShowWindow(hDlg,SW_SHOW);

  return hDlg;

}


//=============================================================================
//
//  EditFindNext()
//
BOOL EditFindNext(HWND hwnd,LPCEDITFINDREPLACE lpefr,BOOL fExtendSelection)
{

  struct TextToFind ttf;
  int iPos;
  int iSelPos, iSelAnchor;
  char szFind2[512];
  BOOL bSuppressNotFound = FALSE;

  if (!lstrlenA(lpefr->szFind))
    return /*EditFindReplaceDlg(hwnd,lpefr,FALSE)*/FALSE;

  lstrcpynA(szFind2,lpefr->szFind,COUNTOF(szFind2));
  if (lpefr->bTransformBS)
    TransformBackslashes(szFind2,(lpefr->fuFlags & SCFIND_REGEXP),
      (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));

  if (lstrlenA(szFind2) == 0)
  {
    InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
    return FALSE;
  }

  iSelPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iSelAnchor = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  ZeroMemory(&ttf,sizeof(ttf));

  ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  ttf.chrg.cpMax = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  ttf.lpstrText = szFind2;

  iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf);

  if (iPos == -1 && ttf.chrg.cpMin > 0 && !lpefr->bNoFindWrap && !fExtendSelection) {
    if (IDOK == InfoBox(MBOKCANCEL,L"MsgFindWrap1",IDS_FIND_WRAPFW)) {
      ttf.chrg.cpMin = 0;
      iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf);
    }
    else
      bSuppressNotFound = TRUE;
  }

  if (iPos == -1)
  {
    // notfound
    if (!bSuppressNotFound)
      InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
    return FALSE;
  }

  if (!fExtendSelection)
    EditSelectEx(hwnd,ttf.chrgText.cpMin,ttf.chrgText.cpMax);
  else
    EditSelectEx(hwnd,min(iSelAnchor,iSelPos),ttf.chrgText.cpMax);

  return TRUE;

}


//=============================================================================
//
//  EditFindPrev()
//
BOOL EditFindPrev(HWND hwnd,LPCEDITFINDREPLACE lpefr,BOOL fExtendSelection)
{

  struct TextToFind ttf;
  int iPos;
  int iSelPos, iSelAnchor;
  int iLength;
  char szFind2[512];
  BOOL bSuppressNotFound = FALSE;

  if (!lstrlenA(lpefr->szFind))
    return /*EditFindReplaceDlg(hwnd,lpefr,FALSE)*/FALSE;

  lstrcpynA(szFind2,lpefr->szFind,COUNTOF(szFind2));
  if (lpefr->bTransformBS)
    TransformBackslashes(szFind2,(lpefr->fuFlags & SCFIND_REGEXP),
      (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));

  if (lstrlenA(szFind2) == 0)
  {
    InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
    return FALSE;
  }

  iSelPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iSelAnchor = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);

  ZeroMemory(&ttf,sizeof(ttf));

  ttf.chrg.cpMin = max(0,(int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0));
  ttf.chrg.cpMax = 0;
  ttf.lpstrText = szFind2;

  iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf);

  iLength = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  if (iPos == -1 && ttf.chrg.cpMin < iLength && !lpefr->bNoFindWrap && !fExtendSelection) {
    if (IDOK == InfoBox(MBOKCANCEL,L"MsgFindWrap2",IDS_FIND_WRAPRE)) {
      ttf.chrg.cpMin = iLength;
      iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf);
    }
    else
      bSuppressNotFound = TRUE;
  }

  if (iPos == -1)
  {
    // notfound
    if (!bSuppressNotFound)
      InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
    return FALSE;
  }

  if (!fExtendSelection)
    EditSelectEx(hwnd,ttf.chrgText.cpMin,ttf.chrgText.cpMax);
  else
    EditSelectEx(hwnd,max(iSelPos,iSelAnchor),ttf.chrgText.cpMin);

  return TRUE;

}


//=============================================================================
//
//  EditReplace()
//
BOOL EditReplace(HWND hwnd,LPCEDITFINDREPLACE lpefr)
{

  struct TextToFind ttf;
  int iPos;
  int iSelStart;
  int iSelEnd;
  int iReplaceMsg = (lpefr->fuFlags & SCFIND_REGEXP) ? SCI_REPLACETARGETRE : SCI_REPLACETARGET;
  char szFind2[512];
  char *pszReplace2;
  BOOL bSuppressNotFound = FALSE;

  if (!lstrlenA(lpefr->szFind))
    return /*EditFindReplaceDlg(hwnd,lpefr,TRUE)*/FALSE;

  lstrcpynA(szFind2,lpefr->szFind,COUNTOF(szFind2));
  if (lpefr->bTransformBS)
    TransformBackslashes(szFind2,(lpefr->fuFlags & SCFIND_REGEXP),
      (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));

  if (lstrlenA(szFind2) == 0)
  {
    InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
    return FALSE;
  }

  if (lstrcmpA(lpefr->szReplace,"^c") == 0) {
    iReplaceMsg = SCI_REPLACETARGET;
    pszReplace2 = EditGetClipboardText(hwnd);
  }
  else {
    //lstrcpyA(szReplace2,lpefr->szReplace);
    pszReplace2 = StrDupA(lpefr->szReplace);
    if (lpefr->bTransformBS)
      TransformBackslashes(pszReplace2,(lpefr->fuFlags & SCFIND_REGEXP),
        (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));
  }

  if (!pszReplace2)
    pszReplace2 = StrDupA("");

  iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

  ZeroMemory(&ttf,sizeof(ttf));

  ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0); // Start!
  ttf.chrg.cpMax = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  ttf.lpstrText = szFind2;

  iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf);

  if (iPos == -1 && ttf.chrg.cpMin > 0 && !lpefr->bNoFindWrap) {
    if (IDOK == InfoBox(MBOKCANCEL,L"MsgFindWrap1",IDS_FIND_WRAPFW)) {
      ttf.chrg.cpMin = 0;
      iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf);
    }
    else
      bSuppressNotFound = TRUE;
  }

  if (iPos == -1)
  {
    // notfound
    LocalFree(pszReplace2);
    if (!bSuppressNotFound)
      InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
    return FALSE;
  }

  if (iSelStart != ttf.chrgText.cpMin || iSelEnd != ttf.chrgText.cpMax) {
    LocalFree(pszReplace2);
    EditSelectEx(hwnd,ttf.chrgText.cpMin,ttf.chrgText.cpMax);
    return FALSE;
  }

  SendMessage(hwnd,SCI_SETTARGETSTART,ttf.chrgText.cpMin,0);
  SendMessage(hwnd,SCI_SETTARGETEND,ttf.chrgText.cpMax,0);
  SendMessage(hwnd,iReplaceMsg,(WPARAM)-1,(LPARAM)pszReplace2);

  ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_GETTARGETEND,0,0);
  ttf.chrg.cpMax = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);

  iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf);

  bSuppressNotFound = FALSE;
  if (iPos == -1 && ttf.chrg.cpMin > 0 && !lpefr->bNoFindWrap) {
    if (IDOK == InfoBox(MBOKCANCEL,L"MsgFindWrap1",IDS_FIND_WRAPFW)) {
      ttf.chrg.cpMin = 0;
      iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf);
    }
    else
      bSuppressNotFound = TRUE;
  }

  if (iPos != -1)
    EditSelectEx(hwnd,ttf.chrgText.cpMin,ttf.chrgText.cpMax);

  else {
    EditSelectEx(hwnd,
      (int)SendMessage(hwnd,SCI_GETTARGETEND,0,0),
      (int)SendMessage(hwnd,SCI_GETTARGETEND,0,0));
    if (!bSuppressNotFound)
      InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
  }

  LocalFree(pszReplace2);
  return TRUE;

}


//=============================================================================
//
//  EditReplaceAll()
//
BOOL EditReplaceAll(HWND hwnd,LPCEDITFINDREPLACE lpefr,BOOL bShowInfo)
{

  struct TextToFind ttf;
  int iPos;
  int iCount = 0;
  int iReplaceMsg = (lpefr->fuFlags & SCFIND_REGEXP) ? SCI_REPLACETARGETRE : SCI_REPLACETARGET;
  char szFind2[512];
  char *pszReplace2;
  BOOL bRegexStartOfLine;
  BOOL bRegexStartOrEndOfLine;

  if (!lstrlenA(lpefr->szFind))
    return /*EditFindReplaceDlg(hwnd,lpefr,TRUE)*/FALSE;

  // Show wait cursor...
  BeginWaitCursor();

  lstrcpynA(szFind2,lpefr->szFind,COUNTOF(szFind2));
  if (lpefr->bTransformBS)
    TransformBackslashes(szFind2,(lpefr->fuFlags & SCFIND_REGEXP),
      (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));

  if (lstrlenA(szFind2) == 0)
  {
    InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
    return FALSE;
  }

  bRegexStartOfLine =
    (szFind2[0] == '^');
  bRegexStartOrEndOfLine =
    (lpefr->fuFlags & SCFIND_REGEXP &&
      (!lstrcmpA(szFind2,"$") || !lstrcmpA(szFind2,"^") || !lstrcmpA(szFind2,"^$")));

  if (lstrcmpA(lpefr->szReplace,"^c") == 0) {
    iReplaceMsg = SCI_REPLACETARGET;
    pszReplace2 = EditGetClipboardText(hwnd);
  }
  else {
    //lstrcpyA(szReplace2,lpefr->szReplace);
    pszReplace2 = StrDupA(lpefr->szReplace);
    if (lpefr->bTransformBS)
      TransformBackslashes(pszReplace2,(lpefr->fuFlags & SCFIND_REGEXP),
        (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));
  }

  if (!pszReplace2)
    pszReplace2 = StrDupA("");

  ZeroMemory(&ttf,sizeof(ttf));

  ttf.chrg.cpMin = 0;
  ttf.chrg.cpMax = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  ttf.lpstrText = szFind2;

  while ((iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf)) != -1)
  {
    int iReplacedLen;
    //char ch;

    if (iCount == 0 && bRegexStartOrEndOfLine) {
      if (0 == SendMessage(hwnd,SCI_GETLINEENDPOSITION,0,0)) {
        iPos = 0;
        ttf.chrgText.cpMin = 0;
        ttf.chrgText.cpMax = 0;
      }
    }

    if (++iCount == 1)
      SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

    if ((ULONGLONG)SendMessage(hwnd,SCI_GETLENGTH,0,0) + 4096 > LG_EDITOR_MAX_DOC) {
      MsgBox(MBWARN,IDS_ERR_DOC_LIMIT_EDIT);
      break;
    }

    SendMessage(hwnd,SCI_SETTARGETSTART,ttf.chrgText.cpMin,0);
    SendMessage(hwnd,SCI_SETTARGETEND,ttf.chrgText.cpMax,0);
    iReplacedLen = (int)SendMessage(hwnd,iReplaceMsg,(WPARAM)-1,(LPARAM)pszReplace2);

    ttf.chrg.cpMin = ttf.chrgText.cpMin + iReplacedLen;
    ttf.chrg.cpMax = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);

    if (ttf.chrg.cpMin == ttf.chrg.cpMax)
      break;

    //ch = (char)SendMessage(hwnd,SCI_GETCHARAT,SendMessage(hwnd,SCI_GETTARGETEND,0,0),0);

    if (/*ch == '\r' || ch == '\n' || iReplacedLen == 0 || */
        ttf.chrgText.cpMin == ttf.chrgText.cpMax &&
        !(bRegexStartOrEndOfLine && iReplacedLen > 0))
      ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_POSITIONAFTER,ttf.chrg.cpMin,0);
    if (bRegexStartOfLine) {
      int iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)ttf.chrg.cpMin,0);
      int ilPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
      if (ilPos == ttf.chrg.cpMin)
        ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine+1,0);
      if (ttf.chrg.cpMin == ttf.chrg.cpMax)
        break;
    }
  }

  if (iCount)
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);

  // Remove wait cursor
  EndWaitCursor();

  if (bShowInfo) {
    if (iCount > 0)
      InfoBox(0,L"MsgReplaceCount",IDS_REPLCOUNT,iCount);
    else
      InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
  }

  LocalFree(pszReplace2);
  return TRUE;

}


//=============================================================================
//
//  EditCountMatches()
//
//  Same search loop as EditReplaceAll() without replacing. With bMark the
//  matches are painted with SI_FIND_INDICATOR; the indicator is always
//  cleared first. Returns the match count, or -1 for an empty pattern.
//
int EditCountMatches(HWND hwnd,LPCEDITFINDREPLACE lpefr,BOOL bMark)
{
  return EditCountMatchesEx(hwnd,lpefr,bMark,NULL);
}

// *piCurrent: 1-based index of the match that exactly equals the current
// selection, 0 if the selection is not a match.
int EditCountMatchesEx(HWND hwnd,LPCEDITFINDREPLACE lpefr,BOOL bMark,int *piCurrent)
{
  struct TextToFind ttf;
  int iPos, iLen;
  int iCount = 0;
  int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  if (piCurrent)
    *piCurrent = 0;
  char szFind2[512];
  BOOL bRegexStartOfLine;

  iLen = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  SendMessage(hwnd,SCI_INDICSETSTYLE,SI_FIND_INDICATOR,INDIC_ROUNDBOX);
  SendMessage(hwnd,SCI_INDICSETFORE,SI_FIND_INDICATOR,(LPARAM)RGB(0,160,255));
  SendMessage(hwnd,SCI_INDICSETALPHA,SI_FIND_INDICATOR,90);
  SendMessage(hwnd,SCI_INDICSETUNDER,SI_FIND_INDICATOR,1);
  SendMessage(hwnd,SCI_SETINDICATORCURRENT,SI_FIND_INDICATOR,0);
  SendMessage(hwnd,SCI_SETINDICATORVALUE,1,0);
  SendMessage(hwnd,SCI_INDICATORCLEARRANGE,0,iLen);

  lstrcpynA(szFind2,lpefr->szFind,COUNTOF(szFind2));
  if (lpefr->bTransformBS)
    TransformBackslashes(szFind2,(lpefr->fuFlags & SCFIND_REGEXP),
      (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));
  if (lstrlenA(szFind2) == 0)
    return -1;

  bRegexStartOfLine = (lpefr->fuFlags & SCFIND_REGEXP) && szFind2[0] == '^';

  ZeroMemory(&ttf,sizeof(ttf));
  ttf.chrg.cpMin = 0;
  ttf.chrg.cpMax = iLen;
  ttf.lpstrText = szFind2;

  BeginWaitCursor();
  while (ttf.chrg.cpMin <= iLen &&
         (iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf)) != -1)
  {
    iCount++;
    if (piCurrent && ttf.chrgText.cpMin == iSelStart && ttf.chrgText.cpMax == iSelEnd &&
        iSelEnd > iSelStart)
      *piCurrent = iCount;
    if (iCount >= 100000)
      break;
    if (bMark && ttf.chrgText.cpMax > ttf.chrgText.cpMin)
      SendMessage(hwnd,SCI_INDICATORFILLRANGE,ttf.chrgText.cpMin,
                  ttf.chrgText.cpMax - ttf.chrgText.cpMin);

    ttf.chrg.cpMin = ttf.chrgText.cpMax;
    if (ttf.chrgText.cpMin == ttf.chrgText.cpMax) {
      if (ttf.chrg.cpMin >= iLen)
        break;
      ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_POSITIONAFTER,ttf.chrg.cpMin,0);
    }
    if (bRegexStartOfLine) {
      int iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)ttf.chrg.cpMin,0);
      if ((int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0) != ttf.chrg.cpMin)
        ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine+1,0);
    }
    if (ttf.chrg.cpMin >= iLen && ttf.chrgText.cpMin != ttf.chrgText.cpMax)
      break;
  }
  EndWaitCursor();
  return iCount;
}


void EditClearFindMarks(HWND hwnd)
{
  SendMessage(hwnd,SCI_SETINDICATORCURRENT,SI_FIND_INDICATOR,0);
  SendMessage(hwnd,SCI_INDICATORCLEARRANGE,0,SendMessage(hwnd,SCI_GETLENGTH,0,0));
}


//=============================================================================
//
//  EditReplaceAllInSelection()
//
BOOL EditReplaceAllInSelection(HWND hwnd,LPCEDITFINDREPLACE lpefr,BOOL bShowInfo)
{

  struct TextToFind ttf;
  int iPos;
  int iCount = 0;
  int iReplaceMsg = (lpefr->fuFlags & SCFIND_REGEXP) ? SCI_REPLACETARGETRE : SCI_REPLACETARGET;
  BOOL fCancel = FALSE;
  char szFind2[512];
  char *pszReplace2;
  BOOL bRegexStartOfLine;
  BOOL bRegexStartOrEndOfLine;

  if (SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0))
  {
    MsgBox(MBINFO,IDS_SELRECT);
    return FALSE;
  }

  if (!lstrlenA(lpefr->szFind))
    return /*EditFindReplaceDlg(hwnd,lpefr,TRUE)*/FALSE;

  // Show wait cursor...
  BeginWaitCursor();

  lstrcpynA(szFind2,lpefr->szFind,COUNTOF(szFind2));
  if (lpefr->bTransformBS)
    TransformBackslashes(szFind2,(lpefr->fuFlags & SCFIND_REGEXP),
      (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));

  if (lstrlenA(szFind2) == 0)
  {
    InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
    return FALSE;
  }

  bRegexStartOfLine =
    (szFind2[0] == '^');
  bRegexStartOrEndOfLine =
    (lpefr->fuFlags & SCFIND_REGEXP &&
      (!lstrcmpA(szFind2,"$") || !lstrcmpA(szFind2,"^") || !lstrcmpA(szFind2,"^$")));

  if (lstrcmpA(lpefr->szReplace,"^c") == 0) {
    iReplaceMsg = SCI_REPLACETARGET;
    pszReplace2 = EditGetClipboardText(hwnd);
  }
  else {
    //lstrcpyA(szReplace2,lpefr->szReplace);
    pszReplace2 = StrDupA(lpefr->szReplace);
    if (lpefr->bTransformBS)
      TransformBackslashes(pszReplace2,(lpefr->fuFlags & SCFIND_REGEXP),
        (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0));
  }

  if (!pszReplace2)
    pszReplace2 = StrDupA("");

  ZeroMemory(&ttf,sizeof(ttf));

  ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  ttf.chrg.cpMax = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  ttf.lpstrText = szFind2;

  while ((iPos = (int)SendMessage(hwnd,SCI_FINDTEXT,lpefr->fuFlags,(LPARAM)&ttf)) != -1 && !fCancel)
  {
    if (ttf.chrgText.cpMin >= SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0) &&
        ttf.chrgText.cpMax <= SendMessage(hwnd,SCI_GETSELECTIONEND,0,0))
    {
      int iReplacedLen;
      //char ch;

      if (ttf.chrg.cpMin == 0 && iCount == 0 && bRegexStartOrEndOfLine) {
        if (0 == SendMessage(hwnd,SCI_GETLINEENDPOSITION,0,0)) {
          iPos = 0;
          ttf.chrgText.cpMin = 0;
          ttf.chrgText.cpMax = 0;
        }
      }

      if (++iCount == 1)
        SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);

      if ((ULONGLONG)SendMessage(hwnd,SCI_GETLENGTH,0,0) + 4096 > LG_EDITOR_MAX_DOC) {
        MsgBox(MBWARN,IDS_ERR_DOC_LIMIT_EDIT);
        break;
      }

      SendMessage(hwnd,SCI_SETTARGETSTART,ttf.chrgText.cpMin,0);
      SendMessage(hwnd,SCI_SETTARGETEND,ttf.chrgText.cpMax,0);
      iReplacedLen = (int)SendMessage(hwnd,iReplaceMsg,(WPARAM)-1,(LPARAM)pszReplace2);

      ttf.chrg.cpMin = ttf.chrgText.cpMin + iReplacedLen;
      ttf.chrg.cpMax = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);

      if (ttf.chrg.cpMin == ttf.chrg.cpMax)
        fCancel = TRUE;

      //ch = (char)SendMessage(hwnd,SCI_GETCHARAT,SendMessage(hwnd,SCI_GETTARGETEND,0,0),0);

      if (/*ch == '\r' || ch == '\n' || iReplacedLen == 0 || */
          ttf.chrgText.cpMin == ttf.chrgText.cpMax &&
          !(bRegexStartOrEndOfLine && iReplacedLen > 0))
        ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_POSITIONAFTER,ttf.chrg.cpMin,0);
      if (bRegexStartOfLine) {
        int iLine = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)ttf.chrg.cpMin,0);
        int ilPos = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine,0);
        if (ilPos == ttf.chrg.cpMin)
          ttf.chrg.cpMin = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)iLine+1,0);
        if (ttf.chrg.cpMin == ttf.chrg.cpMax)
          break;
      }
    }

    else
      // gone across selection, cancel
      fCancel = TRUE;
  }

  if (iCount) {

    if (SendMessage(hwnd,SCI_GETSELECTIONEND,0,0) <
        SendMessage(hwnd,SCI_GETTARGETEND,0,0)) {

      int iAnchorPos = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
      int iCurrentPos = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);

      if (iAnchorPos > iCurrentPos)
        iAnchorPos = (int)SendMessage(hwnd,SCI_GETTARGETEND,0,0);
      else
        iCurrentPos = (int)SendMessage(hwnd,SCI_GETTARGETEND,0,0);

      EditSelectEx(hwnd,iAnchorPos,iCurrentPos);
    }

    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
  }

  // Remove wait cursor
  EndWaitCursor();

  if (bShowInfo) {
    if (iCount > 0)
      InfoBox(0,L"MsgReplaceCount",IDS_REPLCOUNT,iCount);
    else
      InfoBox(0,L"MsgNotFound",IDS_NOTFOUND);
  }

  LocalFree(pszReplace2);
  return TRUE;

}


//=============================================================================
//
//  EditLinenumDlgProc()
//
INT_PTR CALLBACK EditLinenumDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{

  switch(umsg)
  {

    case WM_INITDIALOG:
      {

        int iCurLine = (int)SendMessage(hwndEdit,SCI_LINEFROMPOSITION,
                         SendMessage(hwndEdit,SCI_GETCURRENTPOS,0,0),0)+1;

        SetDlgItemInt(hwnd,IDC_LINENUM,iCurLine,FALSE);
        SendDlgItemMessage(hwnd,IDC_LINENUM,EM_LIMITTEXT,15,0);

        SendDlgItemMessage(hwnd,IDC_COLNUM,EM_LIMITTEXT,15,0);

        CenterDlgInParent(hwnd);

      }
      return TRUE;


    case WM_COMMAND:

      switch(LOWORD(wParam))
      {

        case IDOK: {

          BOOL fTranslated;
          BOOL fTranslated2;

          int iNewCol;

          int iNewLine = (int)GetDlgItemInt(hwnd,IDC_LINENUM,&fTranslated,FALSE);
          int iMaxLine = (int)SendMessage(hwndEdit,SCI_GETLINECOUNT,0,0);

          if (SendDlgItemMessage(hwnd,IDC_COLNUM,WM_GETTEXTLENGTH,0,0) > 0)
            iNewCol = GetDlgItemInt(hwnd,IDC_COLNUM,&fTranslated2,FALSE);
          else {
            iNewCol = 1;
            fTranslated2 = TRUE;
          }

          if (!fTranslated || !fTranslated2)
          {
            PostMessage(hwnd,WM_NEXTDLGCTL,(WPARAM)(GetDlgItem(hwnd,(!fTranslated) ? IDC_LINENUM : IDC_COLNUM)),1);
            return TRUE;
          }

          if (iNewLine > 0 && iNewLine <= iMaxLine && iNewCol > 0)
          {
            //int iNewPos  = SendMessage(hwndEdit,SCI_POSITIONFROMLINE,(WPARAM)iNewLine-1,0);
            //int iLineEndPos = SendMessage(hwndEdit,SCI_GETLINEENDPOSITION,(WPARAM)iNewLine-1,0);

            //while (iNewCol-1 > SendMessage(hwndEdit,SCI_GETCOLUMN,(WPARAM)iNewPos,0))
            //{
            //  if (iNewPos >= iLineEndPos)
            //    break;

            //  iNewPos = SendMessage(hwndEdit,SCI_POSITIONAFTER,(WPARAM)iNewPos,0);
            //}

            //iNewPos = min(iNewPos,iLineEndPos);
            //SendMessage(hwndEdit,SCI_GOTOPOS,(WPARAM)iNewPos,0);
            //SendMessage(hwndEdit,SCI_CHOOSECARETX,0,0);

            EditJumpTo(hwndEdit,iNewLine,iNewCol);

            EndDialog(hwnd,IDOK);
          }

          else
            PostMessage(hwnd,WM_NEXTDLGCTL,(WPARAM)(GetDlgItem(hwnd,(!(iNewLine > 0 && iNewLine <= iMaxLine)) ? IDC_LINENUM : IDC_COLNUM)),1);

          }
          break;


        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;

      }

      return TRUE;

  }

  return FALSE;

}


//=============================================================================
//
//  EditLinenumDlg()
//
BOOL EditLinenumDlg(HWND hwnd)
{

  if (IDOK == ThemedDialogBoxParam(g_hInstance,MAKEINTRESOURCE(IDD_LINENUM),
                             GetParent(hwnd),EditLinenumDlgProc,(LPARAM)hwnd))
    return TRUE;

  else
    return FALSE;

}


//=============================================================================
//
//  EditModifyLinesDlg()
//
//  Controls: 100 Input
//            101 Input
//
typedef struct _modlinesdata {
  LPWSTR pwsz1;
  LPWSTR pwsz2;
} MODLINESDATA, *PMODLINESDATA;


INT_PTR CALLBACK EditModifyLinesDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{
  static PMODLINESDATA pdata;

  static int id_hover;
  static int id_capture;

  static HFONT hFontNormal;
  static HFONT hFontHover;

  static HCURSOR hCursorNormal;
  static HCURSOR hCursorHover;

  switch(umsg)
  {
    case WM_INITDIALOG:
      {
        LOGFONT lf;

        id_hover = 0;
        id_capture = 0;

        if (NULL == (hFontNormal = (HFONT)SendDlgItemMessage(hwnd,200,WM_GETFONT,0,0)))
          hFontNormal = GetStockObject(DEFAULT_GUI_FONT);
        GetObject(hFontNormal,sizeof(LOGFONT),&lf);
        lf.lfUnderline = TRUE;
        hFontHover = CreateFontIndirect(&lf);

        hCursorNormal = LoadCursor(NULL,MAKEINTRESOURCE(IDC_ARROW));
        if (!(hCursorHover = LoadCursor(NULL,MAKEINTRESOURCE(IDC_HAND))))
          hCursorHover = LoadCursor(g_hInstance,MAKEINTRESOURCE(IDC_ARROW));

        pdata = (PMODLINESDATA)lParam;
        SetDlgItemTextW(hwnd,100,pdata->pwsz1);
        SendDlgItemMessage(hwnd,100,EM_LIMITTEXT,255,0);
        SetDlgItemTextW(hwnd,101,pdata->pwsz2);
        SendDlgItemMessage(hwnd,101,EM_LIMITTEXT,255,0);
        CenterDlgInParent(hwnd);
      }
      return TRUE;

    case WM_DESTROY:
      DeleteObject(hFontHover);
      return FALSE;

    case WM_NCACTIVATE:
      if (!(BOOL)wParam) {
        if (id_hover != 0) {
          int _id_hover = id_hover;
          id_hover = 0;
          id_capture = 0;
          //InvalidateRect(GetDlgItem(hwnd,id_hover),NULL,FALSE);
        }
      }
      return FALSE;

    case WM_CTLCOLORSTATIC:
      {
        DWORD dwId = GetWindowLong((HWND)lParam,GWL_ID);
        HDC hdc = (HDC)wParam;

        if (dwId >= 200 && dwId <= 205) {
          SetBkMode(hdc,TRANSPARENT);
          if (GetSysColorBrush(COLOR_HOTLIGHT))
            SetTextColor(hdc,GetSysColor(COLOR_HOTLIGHT));
          else
            SetTextColor(hdc,RGB(0,0,255));
          SelectObject(hdc,/*dwId == id_hover?*/hFontHover/*:hFontNormal*/);
          return(LONG_PTR)GetSysColorBrush(COLOR_BTNFACE);
        }
      }
      break;

    case WM_MOUSEMOVE:
      {
        POINT pt = { LOWORD(lParam), HIWORD(lParam) };
        HWND hwndHover = ChildWindowFromPoint(hwnd,pt);
        DWORD dwId = GetWindowLong(hwndHover,GWL_ID);

        if (GetActiveWindow() == hwnd) {
          if (dwId >= 200 && dwId <= 205) {
            if (id_capture == dwId || id_capture == 0) {
              if (id_hover != id_capture || id_hover == 0) {
                id_hover = dwId;
                //InvalidateRect(GetDlgItem(hwnd,dwId),NULL,FALSE);
              }
            }
            else if (id_hover != 0) {
              int _id_hover = id_hover;
              id_hover = 0;
              //InvalidateRect(GetDlgItem(hwnd,_id_hover),NULL,FALSE);
            }
          }
          else if (id_hover != 0) {
            int _id_hover = id_hover;
            id_hover = 0;
            //InvalidateRect(GetDlgItem(hwnd,_id_hover),NULL,FALSE);
          }
          SetCursor(id_hover != 0?hCursorHover:hCursorNormal);
        }
      }
      break;

    case WM_LBUTTONDOWN:
      {
        POINT pt = { LOWORD(lParam), HIWORD(lParam) };
        HWND hwndHover = ChildWindowFromPoint(hwnd,pt);
        DWORD dwId = GetWindowLong(hwndHover,GWL_ID);

        if (dwId >= 200 && dwId <= 205) {
          GetCapture();
          id_hover = dwId;
          id_capture = dwId;
          //InvalidateRect(GetDlgItem(hwnd,dwId),NULL,FALSE);
        }
        SetCursor(id_hover != 0?hCursorHover:hCursorNormal);
      }
      break;

    case WM_LBUTTONUP:
      {
        POINT pt = { LOWORD(lParam), HIWORD(lParam) };
        HWND hwndHover = ChildWindowFromPoint(hwnd,pt);
        DWORD dwId = GetWindowLong(hwndHover,GWL_ID);
        if (id_capture != 0) {
          ReleaseCapture();
          if (id_hover == id_capture) {
            int id_focus = GetWindowLong(GetFocus(),GWL_ID);
            if (id_focus == 100 || id_focus == 101) {
              WCHAR wch[8];
              GetDlgItemText(hwnd,id_capture,wch,COUNTOF(wch));
              SendDlgItemMessage(hwnd,id_focus,EM_SETSEL,(WPARAM)0,(LPARAM)-1);
              SendDlgItemMessage(hwnd,id_focus,EM_REPLACESEL,(WPARAM)TRUE,(LPARAM)wch);
              PostMessage(hwnd,WM_NEXTDLGCTL,(WPARAM)(GetFocus()),1);
            }
          }
          id_capture = 0;
        }
        SetCursor(id_hover != 0?hCursorHover:hCursorNormal);
      }
      break;

    case WM_CANCELMODE:
      if (id_capture != 0) {
        ReleaseCapture();
        id_hover = 0;
        id_capture = 0;
        SetCursor(hCursorNormal);
      }
      break;
    case WM_COMMAND:
      switch(LOWORD(wParam))
      {
        case IDOK: {
            GetDlgItemTextW(hwnd,100,pdata->pwsz1,256);
            GetDlgItemTextW(hwnd,101,pdata->pwsz2,256);
            EndDialog(hwnd,IDOK);
          }
          break;
        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;
      }
      return TRUE;
  }
  return FALSE;
}


//=============================================================================
//
//  EditModifyLinesDlg()
//
BOOL EditModifyLinesDlg(HWND hwnd,LPWSTR pwsz1,LPWSTR pwsz2)
{

  INT_PTR iResult;
  MODLINESDATA data = { pwsz1, pwsz2 };

  iResult = ThemedDialogBoxParam(
              g_hInstance,
              MAKEINTRESOURCEW(IDD_MODIFYLINES),
              hwnd,
              EditModifyLinesDlgProc,
              (LPARAM)&data);

  return (iResult == IDOK) ? TRUE : FALSE;

}


//=============================================================================
//
//  EditAlignDlgProc()
//
//  Controls: 100 Radio Button
//            101 Radio Button
//            102 Radio Button
//            103 Radio Button
//            104 Radio Button
//
INT_PTR CALLBACK EditAlignDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{
  static int *piAlignMode;
  switch(umsg)
  {
    case WM_INITDIALOG:
      {
        piAlignMode = (int*)lParam;
        CheckRadioButton(hwnd,100,104,*piAlignMode+100);
        CenterDlgInParent(hwnd);
      }
      return TRUE;
    case WM_COMMAND:
      switch(LOWORD(wParam))
      {
        case IDOK: {
            *piAlignMode = 0;
            if (IsDlgButtonChecked(hwnd,100) == BST_CHECKED)
              *piAlignMode = ALIGN_LEFT;
            else if (IsDlgButtonChecked(hwnd,101) == BST_CHECKED)
              *piAlignMode = ALIGN_RIGHT;
            else if (IsDlgButtonChecked(hwnd,102) == BST_CHECKED)
              *piAlignMode = ALIGN_CENTER;
            else if (IsDlgButtonChecked(hwnd,103) == BST_CHECKED)
              *piAlignMode = ALIGN_JUSTIFY;
            else if (IsDlgButtonChecked(hwnd,104) == BST_CHECKED)
              *piAlignMode = ALIGN_JUSTIFY_EX;
            EndDialog(hwnd,IDOK);
          }
          break;
        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;
      }
      return TRUE;
  }
  return FALSE;
}


//=============================================================================
//
//  EditAlignDlg()
//
BOOL EditAlignDlg(HWND hwnd,int *piAlignMode)
{

  INT_PTR iResult;

  iResult = ThemedDialogBoxParam(
              g_hInstance,
              MAKEINTRESOURCEW(IDD_ALIGN),
              hwnd,
              EditAlignDlgProc,
              (LPARAM)piAlignMode);

  return (iResult == IDOK) ? TRUE : FALSE;

}


//=============================================================================
//
//  EditEncloseSelectionDlgProc()
//
//  Controls: 100 Input
//            101 Input
//
typedef struct _encloseselectiondata {
  LPWSTR pwsz1;
  LPWSTR pwsz2;
} ENCLOSESELDATA, *PENCLOSESELDATA;


INT_PTR CALLBACK EditEncloseSelectionDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{
  static PENCLOSESELDATA pdata;
  switch(umsg)
  {
    case WM_INITDIALOG:
      {
        pdata = (PENCLOSESELDATA)lParam;
        SendDlgItemMessage(hwnd,100,EM_LIMITTEXT,255,0);
        SetDlgItemTextW(hwnd,100,pdata->pwsz1);
        SendDlgItemMessage(hwnd,101,EM_LIMITTEXT,255,0);
        SetDlgItemTextW(hwnd,101,pdata->pwsz2);
        CenterDlgInParent(hwnd);
      }
      return TRUE;
    case WM_COMMAND:
      switch(LOWORD(wParam))
      {
        case IDOK: {
            GetDlgItemTextW(hwnd,100,pdata->pwsz1,256);
            GetDlgItemTextW(hwnd,101,pdata->pwsz2,256);
            EndDialog(hwnd,IDOK);
          }
          break;
        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;
      }
      return TRUE;
  }
  return FALSE;
}


//=============================================================================
//
//  EditEncloseSelectionDlg()
//
BOOL EditEncloseSelectionDlg(HWND hwnd,LPWSTR pwszOpen,LPWSTR pwszClose)
{

  INT_PTR iResult;
  ENCLOSESELDATA data = { pwszOpen, pwszClose };

  iResult = ThemedDialogBoxParam(
              g_hInstance,
              MAKEINTRESOURCEW(IDD_ENCLOSESELECTION),
              hwnd,
              EditEncloseSelectionDlgProc,
              (LPARAM)&data);

  return (iResult == IDOK) ? TRUE : FALSE;

}


//=============================================================================
//
//  EditInsertTagDlgProc()
//
//  Controls: 100 Input
//            101 Input
//
typedef struct _tagsdata {
  LPWSTR pwsz1;
  LPWSTR pwsz2;
} TAGSDATA, *PTAGSDATA;


INT_PTR CALLBACK EditInsertTagDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{
  static PTAGSDATA pdata;
  switch(umsg)
  {
    case WM_INITDIALOG:
      {
        pdata = (PTAGSDATA)lParam;
        SendDlgItemMessage(hwnd,100,EM_LIMITTEXT,254,0);
        SetDlgItemTextW(hwnd,100,L"<tag>");
        SendDlgItemMessage(hwnd,101,EM_LIMITTEXT,255,0);
        SetDlgItemTextW(hwnd,101,L"</tag>");
        SetFocus(GetDlgItem(hwnd,100));
        PostMessage(GetDlgItem(hwnd,100),EM_SETSEL,1,4);
        CenterDlgInParent(hwnd);
      }
      return FALSE;
    case WM_COMMAND:
      switch(LOWORD(wParam))
      {
        case 100: {
            if (HIWORD(wParam) == EN_CHANGE) {

              WCHAR wchBuf[256];
              WCHAR wchIns[256] = L"</";
              int  cchIns = 2;
              BOOL bClear = TRUE;

              GetDlgItemTextW(hwnd,100,wchBuf,256);
              if (lstrlen(wchBuf) >= 3) {

                if (wchBuf[0] == L'<') {

                  const WCHAR* pwCur = &wchBuf[1];

                  while (
                    *pwCur &&
                    *pwCur != L'<' &&
                    *pwCur != L'>' &&
                    *pwCur != L' ' &&
                    *pwCur != L'\t' &&
                    (StrChr(L":_-.",*pwCur) || IsCharAlphaNumericW(*pwCur)))

                      wchIns[cchIns++] = *pwCur++;

                  while (
                    *pwCur &&
                    *pwCur != L'>')

                      pwCur++;

                  if (*pwCur == L'>' && *(pwCur-1) != L'/') {
                    wchIns[cchIns++] = L'>';
                    wchIns[cchIns] = L'\0';

                    if (cchIns > 3 &&
                      lstrcmpi(wchIns,L"</base>") &&
                      lstrcmpi(wchIns,L"</bgsound>") &&
                      lstrcmpi(wchIns,L"</br>") &&
                      lstrcmpi(wchIns,L"</embed>") &&
                      lstrcmpi(wchIns,L"</hr>") &&
                      lstrcmpi(wchIns,L"</img>") &&
                      lstrcmpi(wchIns,L"</input>") &&
                      lstrcmpi(wchIns,L"</link>") &&
                      lstrcmpi(wchIns,L"</meta>")) {

                        SetDlgItemTextW(hwnd,101,wchIns);
                        bClear = FALSE;
                    }
                  }
                }
              }
              if (bClear)
                SetDlgItemTextW(hwnd,101,L"");
            }
          }
          break;
        case IDOK: {
            GetDlgItemTextW(hwnd,100,pdata->pwsz1,256);
            GetDlgItemTextW(hwnd,101,pdata->pwsz2,256);
            EndDialog(hwnd,IDOK);
          }
          break;
        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;
      }
      return TRUE;
  }
  return FALSE;
}


//=============================================================================
//
//  EditInsertTagDlg()
//
BOOL EditInsertTagDlg(HWND hwnd,LPWSTR pwszOpen,LPWSTR pwszClose)
{

  INT_PTR iResult;
  TAGSDATA data = { pwszOpen, pwszClose };

  iResult = ThemedDialogBoxParam(
              g_hInstance,
              MAKEINTRESOURCEW(IDD_INSERTTAG),
              hwnd,
              EditInsertTagDlgProc,
              (LPARAM)&data);

  return (iResult == IDOK) ? TRUE : FALSE;

}


//=============================================================================
//
//  EditSortDlgProc()
//
//  Controls: 100-102 Radio Button
//            103-108 Check Box
//
INT_PTR CALLBACK EditSortDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{
  static int *piSortFlags;
  static BOOL bEnableLogicalSort;

  switch(umsg)
  {
    case WM_INITDIALOG:
      {
        piSortFlags = (int*)lParam;
        if (*piSortFlags & SORT_DESCENDING)
          CheckRadioButton(hwnd,100,102,101);
        else if (*piSortFlags & SORT_SHUFFLE) {
          CheckRadioButton(hwnd,100,102,102);
          EnableWindow(GetDlgItem(hwnd,103),FALSE);
          EnableWindow(GetDlgItem(hwnd,104),FALSE);
          EnableWindow(GetDlgItem(hwnd,105),FALSE);
          EnableWindow(GetDlgItem(hwnd,106),FALSE);
          EnableWindow(GetDlgItem(hwnd,107),FALSE);
        }
        else
          CheckRadioButton(hwnd,100,102,100);
        if (*piSortFlags & SORT_MERGEDUP)
          CheckDlgButton(hwnd,103,BST_CHECKED);
        if (*piSortFlags & SORT_UNIQDUP) {
          CheckDlgButton(hwnd,104,BST_CHECKED);
          EnableWindow(GetDlgItem(hwnd,103),FALSE);
        }
        if (*piSortFlags & SORT_UNIQUNIQ)
          CheckDlgButton(hwnd,105,BST_CHECKED);
        if (*piSortFlags & SORT_NOCASE)
          CheckDlgButton(hwnd,106,BST_CHECKED);
        if (GetProcAddress(GetModuleHandle(L"shlwapi"),"StrCmpLogicalW")) {
          if (*piSortFlags & SORT_LOGICAL)
            CheckDlgButton(hwnd,107,BST_CHECKED);
          bEnableLogicalSort = TRUE;
        }
        else {
          EnableWindow(GetDlgItem(hwnd,107),FALSE);
          bEnableLogicalSort = FALSE;
        }
        if (SC_SEL_RECTANGLE != SendMessage(hwndEdit,SCI_GETSELECTIONMODE,0,0)) {
          *piSortFlags &= ~SORT_COLUMN;
          EnableWindow(GetDlgItem(hwnd,108),FALSE);
        }
        else {
          *piSortFlags |= SORT_COLUMN;
          CheckDlgButton(hwnd,108,BST_CHECKED);
        }
        CenterDlgInParent(hwnd);
      }
      return TRUE;
    case WM_COMMAND:
      switch(LOWORD(wParam))
      {
        case IDOK: {
            *piSortFlags = 0;
            if (IsDlgButtonChecked(hwnd,101) == BST_CHECKED)
              *piSortFlags |= SORT_DESCENDING;
            if (IsDlgButtonChecked(hwnd,102) == BST_CHECKED)
              *piSortFlags |= SORT_SHUFFLE;
            if (IsDlgButtonChecked(hwnd,103) == BST_CHECKED)
              *piSortFlags |= SORT_MERGEDUP;
            if (IsDlgButtonChecked(hwnd,104) == BST_CHECKED)
              *piSortFlags |= SORT_UNIQDUP;
            if (IsDlgButtonChecked(hwnd,105) == BST_CHECKED)
              *piSortFlags |= SORT_UNIQUNIQ;
            if (IsDlgButtonChecked(hwnd,106) == BST_CHECKED)
              *piSortFlags |= SORT_NOCASE;
            if (IsDlgButtonChecked(hwnd,107) == BST_CHECKED)
              *piSortFlags |= SORT_LOGICAL;
            if (IsDlgButtonChecked(hwnd,108) == BST_CHECKED)
              *piSortFlags |= SORT_COLUMN;
            EndDialog(hwnd,IDOK);
          }
          break;
        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;
        case 100:
        case 101:
          EnableWindow(GetDlgItem(hwnd,103),IsDlgButtonChecked(hwnd,105) != BST_CHECKED);
          EnableWindow(GetDlgItem(hwnd,104),TRUE);
          EnableWindow(GetDlgItem(hwnd,105),TRUE);
          EnableWindow(GetDlgItem(hwnd,106),TRUE);
          EnableWindow(GetDlgItem(hwnd,107),bEnableLogicalSort);
          break;
        case 102:
          EnableWindow(GetDlgItem(hwnd,103),FALSE);
          EnableWindow(GetDlgItem(hwnd,104),FALSE);
          EnableWindow(GetDlgItem(hwnd,105),FALSE);
          EnableWindow(GetDlgItem(hwnd,106),FALSE);
          EnableWindow(GetDlgItem(hwnd,107),FALSE);
          break;
        case 104:
          EnableWindow(GetDlgItem(hwnd,103),IsDlgButtonChecked(hwnd,104) != BST_CHECKED);
          break;
      }
      return TRUE;
  }
  return FALSE;
}


//=============================================================================
//
//  EditSortDlg()
//
BOOL EditSortDlg(HWND hwnd,int *piSortFlags)
{

  INT_PTR iResult;

  iResult = ThemedDialogBoxParam(
              g_hInstance,
              MAKEINTRESOURCEW(IDD_SORT),
              hwnd,
              EditSortDlgProc,
              (LPARAM)piSortFlags);

  return (iResult == IDOK) ? TRUE : FALSE;

}


//=============================================================================
//
//  FileVars_Init()
//
extern BOOL bNoEncodingTags;
extern int fNoFileVariables;

BOOL FileVars_Init(char *lpData,SIZE_T cbData,LPFILEVARS lpfv) {

  int i;
  char tch[512];
  BOOL bDisableFileVariables = FALSE;

  ZeroMemory(lpfv,sizeof(FILEVARS));
  if ((fNoFileVariables && bNoEncodingTags) || !lpData || !cbData)
    return(TRUE);

  lstrcpynA(tch,lpData,min(cbData+1,COUNTOF(tch)));

  if (!fNoFileVariables) {
    if (FileVars_ParseInt(tch,"enable-local-variables",&i) && (!i))
      bDisableFileVariables = TRUE;

    if (!bDisableFileVariables) {

      if (FileVars_ParseInt(tch,"tab-width",&i)) {
        lpfv->iTabWidth = max(min(i,256),1);
        lpfv->mask |= FV_TABWIDTH;
      }

      if (FileVars_ParseInt(tch,"c-basic-indent",&i)) {
        lpfv->iIndentWidth = max(min(i,256),0);
        lpfv->mask |= FV_INDENTWIDTH;
      }

      if (FileVars_ParseInt(tch,"indent-tabs-mode",&i)) {
        lpfv->bTabsAsSpaces = (i) ? FALSE : TRUE;
        lpfv->mask |= FV_TABSASSPACES;
      }

      if (FileVars_ParseInt(tch,"c-tab-always-indent",&i)) {
        lpfv->bTabIndents = (i) ? TRUE : FALSE;
        lpfv->mask |= FV_TABINDENTS;
      }

      if (FileVars_ParseInt(tch,"truncate-lines",&i)) {
        lpfv->fWordWrap = (i) ? FALSE : TRUE;
        lpfv->mask |= FV_WORDWRAP;
      }

      if (FileVars_ParseInt(tch,"fill-column",&i)) {
        lpfv->iLongLinesLimit = max(min(i,4096),0);
        lpfv->mask |= FV_LONGLINESLIMIT;
      }
    }
  }

  if (!IsUTF8Signature(lpData) && !bNoEncodingTags && !bDisableFileVariables) {

    if (FileVars_ParseStr(tch,"encoding",lpfv->tchEncoding,COUNTOF(lpfv->tchEncoding)))
      lpfv->mask |= FV_ENCODING;
    else if (FileVars_ParseStr(tch,"charset",lpfv->tchEncoding,COUNTOF(lpfv->tchEncoding)))
      lpfv->mask |= FV_ENCODING;
    else if (FileVars_ParseStr(tch,"coding",lpfv->tchEncoding,COUNTOF(lpfv->tchEncoding)))
      lpfv->mask |= FV_ENCODING;
  }

  if (!fNoFileVariables && !bDisableFileVariables) {
    if (FileVars_ParseStr(tch,"mode",lpfv->tchMode,COUNTOF(lpfv->tchMode)))
      lpfv->mask |= FV_MODE;
  }

  if (lpfv->mask == 0 && cbData > COUNTOF(tch)) {

    lstrcpynA(tch,lpData+cbData-COUNTOF(tch)+1,COUNTOF(tch));

    if (!fNoFileVariables) {
      if (FileVars_ParseInt(tch,"enable-local-variables",&i) && (!i))
        bDisableFileVariables = TRUE;

      if (!bDisableFileVariables) {

        if (FileVars_ParseInt(tch,"tab-width",&i)) {
          lpfv->iTabWidth = max(min(i,256),1);
          lpfv->mask |= FV_TABWIDTH;
        }

        if (FileVars_ParseInt(tch,"c-basic-indent",&i)) {
          lpfv->iIndentWidth = max(min(i,256),0);
          lpfv->mask |= FV_INDENTWIDTH;
        }

        if (FileVars_ParseInt(tch,"indent-tabs-mode",&i)) {
          lpfv->bTabsAsSpaces = (i) ? FALSE : TRUE;
          lpfv->mask |= FV_TABSASSPACES;
        }

        if (FileVars_ParseInt(tch,"c-tab-always-indent",&i)) {
          lpfv->bTabIndents = (i) ? TRUE : FALSE;
          lpfv->mask |= FV_TABINDENTS;
        }

        if (FileVars_ParseInt(tch,"truncate-lines",&i)) {
          lpfv->fWordWrap = (i) ? FALSE : TRUE;
          lpfv->mask |= FV_WORDWRAP;
        }

        if (FileVars_ParseInt(tch,"fill-column",&i)) {
          lpfv->iLongLinesLimit = max(min(i,4096),0);
          lpfv->mask |= FV_LONGLINESLIMIT;
        }
      }
    }

    if (!IsUTF8Signature(lpData) && !bNoEncodingTags && !bDisableFileVariables) {

      if (FileVars_ParseStr(tch,"encoding",lpfv->tchEncoding,COUNTOF(lpfv->tchEncoding)))
        lpfv->mask |= FV_ENCODING;
      else if (FileVars_ParseStr(tch,"charset",lpfv->tchEncoding,COUNTOF(lpfv->tchEncoding)))
        lpfv->mask |= FV_ENCODING;
      else if (FileVars_ParseStr(tch,"coding",lpfv->tchEncoding,COUNTOF(lpfv->tchEncoding)))
        lpfv->mask |= FV_ENCODING;
    }

    if (!fNoFileVariables && !bDisableFileVariables) {
      if (FileVars_ParseStr(tch,"mode",lpfv->tchMode,COUNTOF(lpfv->tchMode)))
        lpfv->mask |= FV_MODE;
    }
  }

  if (lpfv->mask & FV_ENCODING)
    lpfv->iEncoding = Encoding_MatchA(lpfv->tchEncoding);

  return(TRUE);
}


//=============================================================================
//
//  FileVars_Apply()
//
extern int iTabWidthG;
extern int iIndentWidthG;
extern BOOL bTabsAsSpacesG;
extern BOOL bTabIndentsG;
extern int fWordWrapG;
extern int iWordWrapMode;
extern int iLongLinesLimitG;

BOOL FileVars_Apply(HWND hwnd,LPFILEVARS lpfv) {

  DOCVIEW *view = &boundDoc->view;
  view->tabWidth = lpfv->mask & FV_TABWIDTH ? lpfv->iTabWidth : iTabWidthG;
  view->indentWidth = lpfv->mask & FV_TABWIDTH ? 0 : iIndentWidthG;
  if (lpfv->mask & FV_INDENTWIDTH) view->indentWidth = lpfv->iIndentWidth;
  view->spaces = lpfv->mask & FV_TABSASSPACES ? lpfv->bTabsAsSpaces : bTabsAsSpacesG;
  view->tabIndents = lpfv->mask & FV_TABINDENTS ? lpfv->bTabIndents : bTabIndentsG;
  view->wrap = lpfv->mask & FV_WORDWRAP ? lpfv->fWordWrap : fWordWrapG;
  view->edge = lpfv->mask & FV_LONGLINESLIMIT ? lpfv->iLongLinesLimit : iLongLinesLimitG;
  view->wrapColumn = 0;
  SendMessage(hwnd,SCI_SETTABWIDTH,view->tabWidth,0);
  SendMessage(hwnd,SCI_SETINDENT,view->indentWidth,0);
  SendMessage(hwnd,SCI_SETUSETABS,!view->spaces,0);
  SendMessage(hwnd,SCI_SETTABINDENTS,view->tabIndents,0);
  int wrapMode = iWordWrapMode ? SC_WRAP_CHAR : SC_WRAP_WORD;
  SendMessage(hwnd,SCI_SETWRAPMODE,view->wrap ? wrapMode : SC_WRAP_NONE,0);
  SendMessage(hwnd,SCI_SETEDGECOLUMN,view->edge,0);

  return(TRUE);
}


//=============================================================================
//
//  FileVars_ParseInt()
//
BOOL FileVars_ParseInt(char* pszData,char* pszName,int* piValue) {

  char tch[32];
  char *pvStart = pszData;
  char chPrev;
  char *pvEnd;
  int  itok;

  while (pvStart = StrStrIA(pvStart,pszName)) {
    chPrev = (pvStart > pszData) ? *(pvStart-1) : 0;
    if (!IsCharAlphaNumericA(chPrev) && chPrev != '-' && chPrev != '_') {
      pvStart += lstrlenA(pszName);
      while (*pvStart == ' ')
        pvStart++;
      if (*pvStart == ':' || *pvStart == '=')
        break;
    }
    else
      pvStart += lstrlenA(pszName);
  }

  if (pvStart) {

    while (*pvStart && StrChrIA(":=\"' \t",*pvStart))
      pvStart++;

    lstrcpynA(tch,pvStart,COUNTOF(tch));

    pvEnd = tch;
    while (*pvEnd && IsCharAlphaNumericA(*pvEnd))
      pvEnd++;
    *pvEnd = 0;
    StrTrimA(tch," \t:=\"'");

    itok = sscanf(tch,"%i",piValue);
    if (itok == 1)
      return(TRUE);

    if (tch[0] == 't') {
      *piValue = 1;
      return(TRUE);
    }

    if (tch[0] == 'n' || tch[0] == 'f') {
      *piValue = 0;
      return(TRUE);
    }
  }
  return(FALSE);
}


//=============================================================================
//
//  FileVars_ParseStr()
//
BOOL FileVars_ParseStr(char* pszData,char* pszName,char* pszValue,int cchValue) {

  char tch[32];
  char *pvStart = pszData;
  char chPrev;
  char *pvEnd;
  BOOL bQuoted = FALSE;

  while (pvStart = StrStrIA(pvStart,pszName)) {
    chPrev = (pvStart > pszData) ? *(pvStart-1) : 0;
    if (!IsCharAlphaNumericA(chPrev) && chPrev != '-' && chPrev != '_') {
      pvStart += lstrlenA(pszName);
      while (*pvStart == ' ')
        pvStart++;
      if (*pvStart == ':' || *pvStart == '=')
        break;
    }
    else
      pvStart += lstrlenA(pszName);
  }

  if (pvStart) {

    while (*pvStart && StrChrIA(":=\"' \t",*pvStart)) {
      if (*pvStart == '\'' || *pvStart == '"')
        bQuoted = TRUE;
      pvStart++;
    }
    lstrcpynA(tch,pvStart,COUNTOF(tch));

    pvEnd = tch;
    while (*pvEnd && (IsCharAlphaNumericA(*pvEnd) || StrChrIA("+-/_",*pvEnd) || (bQuoted && *pvEnd == ' ')))
      pvEnd++;
    *pvEnd = 0;
    StrTrimA(tch," \t:=\"'");

    lstrcpynA(pszValue,tch,cchValue);
    return(TRUE);
  }
  return(FALSE);
}


//=============================================================================
//
//  FileVars_IsUTF8()
//
BOOL FileVars_IsUTF8(LPFILEVARS lpfv) {
  if (lpfv->mask & FV_ENCODING) {
    if (lstrcmpiA(lpfv->tchEncoding,"utf-8") == 0 ||
        lstrcmpiA(lpfv->tchEncoding,"utf8") == 0)
      return(TRUE);
  }
  return(FALSE);
}


//=============================================================================
//
//  FileVars_IsNonUTF8()
//
BOOL FileVars_IsNonUTF8(LPFILEVARS lpfv) {
  if (lpfv->mask & FV_ENCODING) {
    if (lstrlenA(lpfv->tchEncoding) &&
        lstrcmpiA(lpfv->tchEncoding,"utf-8") != 0 &&
        lstrcmpiA(lpfv->tchEncoding,"utf8") != 0)
      return(TRUE);
  }
  return(FALSE);
}


//=============================================================================
//
//  FileVars_IsValidEncoding()
//
BOOL FileVars_IsValidEncoding(LPFILEVARS lpfv) {
  CPINFO cpi;
  if (lpfv->mask & FV_ENCODING &&
      lpfv->iEncoding >= 0 &&
      lpfv->iEncoding < COUNTOF(mEncoding)) {
    if ((mEncoding[lpfv->iEncoding].uFlags & NCP_INTERNAL) ||
         IsValidCodePage(mEncoding[lpfv->iEncoding].uCodePage) &&
         GetCPInfo(mEncoding[lpfv->iEncoding].uCodePage,&cpi)) {
      return(TRUE);
    }
  }
  return(FALSE);
}


//=============================================================================
//
//  FileVars_GetEncoding()
//
int FileVars_GetEncoding(LPFILEVARS lpfv) {
  if (lpfv->mask & FV_ENCODING)
    return(lpfv->iEncoding);
  else
    return(-1);
}


//=============================================================================
//
//  SciInitThemes()
//
//WNDPROC pfnSciWndProc = NULL;
//
//FARPROC pfnOpenThemeData = NULL;
//FARPROC pfnCloseThemeData = NULL;
//FARPROC pfnDrawThemeBackground = NULL;
//FARPROC pfnGetThemeBackgroundContentRect = NULL;
//FARPROC pfnIsThemeActive = NULL;
//FARPROC pfnDrawThemeParentBackground = NULL;
//FARPROC pfnIsThemeBackgroundPartiallyTransparent = NULL;
//
//BOOL bThemesPresent = FALSE;
//extern BOOL bIsAppThemed;
//extern HMODULE hModUxTheme;
//
//void SciInitThemes(HWND hwnd)
//{
//  if (hModUxTheme) {
//
//    pfnOpenThemeData = GetProcAddress(hModUxTheme,"OpenThemeData");
//    pfnCloseThemeData = GetProcAddress(hModUxTheme,"CloseThemeData");
//    pfnDrawThemeBackground = GetProcAddress(hModUxTheme,"DrawThemeBackground");
//    pfnGetThemeBackgroundContentRect = GetProcAddress(hModUxTheme,"GetThemeBackgroundContentRect");
//    pfnIsThemeActive = GetProcAddress(hModUxTheme,"IsThemeActive");
//    pfnDrawThemeParentBackground = GetProcAddress(hModUxTheme,"DrawThemeParentBackground");
//    pfnIsThemeBackgroundPartiallyTransparent = GetProcAddress(hModUxTheme,"IsThemeBackgroundPartiallyTransparent");
//
//    pfnSciWndProc = (WNDPROC)SetWindowLongPtrW(hwnd,GWLP_WNDPROC,(LONG_PTR)&SciThemedWndProc);
//    bThemesPresent = TRUE;
//  }
//}
//
//
////=============================================================================
////
////  SciThemedWndProc()
////
//LRESULT CALLBACK SciThemedWndProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
//{
//  static RECT rcContent;
//
//  if (umsg == WM_NCCALCSIZE) {
//    if (wParam) {
//      LRESULT lresult = CallWindowProcW(pfnSciWndProc,hwnd,WM_NCCALCSIZE,wParam,lParam);
//      NCCALCSIZE_PARAMS *csp = (NCCALCSIZE_PARAMS*)lParam;
//
//      if (bThemesPresent && bIsAppThemed) {
//        HANDLE hTheme = (HANDLE)pfnOpenThemeData(hwnd,L"edit");
//        if(hTheme) {
//          BOOL bSuccess = FALSE;
//          RECT rcClient;
//
//          if(pfnGetThemeBackgroundContentRect(
//              hTheme,NULL,/*EP_EDITTEXT*/1,/*ETS_NORMAL*/1,&csp->rgrc[0],&rcClient) == S_OK) {
//            InflateRect(&rcClient,-1,-1);
//
//            rcContent.left = rcClient.left-csp->rgrc[0].left;
//            rcContent.top = rcClient.top-csp->rgrc[0].top;
//            rcContent.right = csp->rgrc[0].right-rcClient.right;
//            rcContent.bottom = csp->rgrc[0].bottom-rcClient.bottom;
//
//            CopyRect(&csp->rgrc[0],&rcClient);
//            bSuccess = TRUE;
//          }
//          pfnCloseThemeData(hTheme);
//
//          if (bSuccess)
//            return WVR_REDRAW;
//        }
//      }
//      return lresult;
//    }
//  }
//
//  else if (umsg == WM_NCPAINT) {
//    LRESULT lresult = CallWindowProcW(pfnSciWndProc,hwnd,WM_NCPAINT,wParam,lParam);
//    if(bThemesPresent && bIsAppThemed) {
//
//      HANDLE hTheme = (HANDLE)pfnOpenThemeData(hwnd,L"edit");
//      if(hTheme) {
//        RECT rcBorder;
//        RECT rcClient;
//        int nState;
//
//        HDC hdc = GetWindowDC(hwnd);
//
//        GetWindowRect(hwnd,&rcBorder);
//        OffsetRect(&rcBorder,-rcBorder.left,-rcBorder.top);
//
//        CopyRect(&rcClient,&rcBorder);
//        rcClient.left += rcContent.left;
//        rcClient.top += rcContent.top;
//        rcClient.right -= rcContent.right;
//        rcClient.bottom -= rcContent.bottom;
//
//        ExcludeClipRect(hdc,rcClient.left,rcClient.top,rcClient.right,rcClient.bottom);
//
//        if(pfnIsThemeBackgroundPartiallyTransparent(hTheme,/*EP_EDITTEXT*/1,/*ETS_NORMAL*/1))
//          pfnDrawThemeParentBackground(hwnd,hdc,&rcBorder);
//
//        /*
//        ETS_NORMAL = 1
//        ETS_HOT = 2
//        ETS_SELECTED = 3
//        ETS_DISABLED = 4
//        ETS_FOCUSED = 5
//        ETS_READONLY = 6
//        ETS_ASSIST = 7
//        */
//
//        if(!IsWindowEnabled(hwnd))
//          nState = /*ETS_DISABLED*/4;
//        else if (GetFocus() == hwnd)
//          nState = /*ETS_FOCUSED*/5;
//        else if(SendMessage(hwnd,SCI_GETREADONLY,0,0))
//          nState = /*ETS_READONLY*/6;
//        else
//          nState = /*ETS_NORMAL*/1;
//
//        pfnDrawThemeBackground(hTheme,hdc,/*EP_EDITTEXT*/1,nState,&rcBorder,NULL);
//        pfnCloseThemeData(hTheme);
//
//        ReleaseDC(hwnd,hdc);
//        return 0;
//      }
//    }
//    return lresult;
//  }
//
//  return CallWindowProcW(pfnSciWndProc,hwnd,umsg,wParam,lParam);
//}



///   End of Edit.c   \\\
