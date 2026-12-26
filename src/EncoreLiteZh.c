/*
 * EncoreLiteZh — Encore Lite 简体中文汉化（重建版）
 *
 * 目标：Encore Lite (iOS 17) 0.4.12 / 控制应用 + App Store 提示 + EncoreLaunch 启动提示
 * 平台：iOS 16.0 及以上（含 iOS 17.3.1），arm64 / arm64e 进程通用
 *
 * 与旧版补丁的差别：
 *  1. 词典按 iOS 17 版 Encore Lite 的真实文案重建（旧补丁用的是 iOS 16 版文案，键名对不上，
 *     所以很多句子仍显示英文）。
 *  2. 不再依赖 substrate 的 MSHookMessageEx：直接用 libobjc 的 method_setImplementation
 *     做方法替换，因此不挑越狱环境（Dopamine / RootHide / 其它 ellekit 环境都能生效）。
 *  3. 匹配时忽略首尾空白（iOS 17 版大量文案带前导换行），并支持带变量的句子（通配匹配）。
 */

#include <stddef.h>
#include <string.h>

#include "zh_table.h"

typedef void *ID;
typedef void *SEL;
typedef void *MTHD;
typedef void (*IMP)(void);

/* libobjc */
extern ID objc_getClass(const char *name);
extern ID objc_getMetaClass(const char *name);
extern SEL sel_registerName(const char *name);
extern MTHD class_getInstanceMethod(ID cls, SEL name);
extern MTHD class_getClassMethod(ID cls, SEL name);
extern IMP method_getImplementation(MTHD m);
extern IMP method_setImplementation(MTHD m, IMP imp);

/* libSystem */
extern ID objc_msgSend();
extern void *dlsym(void *handle, const char *symbol);
extern void *dlopen(const char *path, int mode);

#define RTLD_LAZY 0x1
#define MY_RTLD_DEFAULT ((void *)-2)

#define W '\x01'
#define MAX_LIT 10
#define OUT_MAX 8192

static SEL s_utf8, s_responds, s_strWithUTF8;

/* ---------------------------------------------------------------- 词典匹配 */

static char g_out[OUT_MAX];
static char g_trim[OUT_MAX];

/* 把 pattern 与 s 匹配，成功则按 zh 模板写入 g_out。
   pattern 里 \x01 表示“任意一段字符”，zh 里的 \x01 依次被替换。 */
static int build_translation(const char *pat, const char *zh, const char *s)
{
    const char *lit[MAX_LIT];
    size_t len[MAX_LIT];
    int n = 0;
    int ends_wild = 0;
    const char *p = pat;

    if (pat[0] == W) return 0; /* 不处理开头通配 */

    while (*p) {
        const char *q = strchr(p, W);
        if (q) {
            lit[n] = p;
            len[n] = (size_t)(q - p);
            n++;
            p = q + 1;
            if (!*p) ends_wild = 1;
        } else {
            lit[n] = p;
            len[n] = strlen(p);
            n++;
            break;
        }
        if (n >= MAX_LIT) return 0;
    }
    if (n == 0) return 0;

    /* 末尾通配时，最后一个字面量尾部空白不参与比较（输入已去掉首尾空白） */
    if (ends_wild) {
        while (len[n - 1] > 0 && (lit[n - 1][len[n - 1] - 1] == ' ' || lit[n - 1][len[n - 1] - 1] == '\t'))
            len[n - 1]--;
    }

    const char *cap[MAX_LIT];
    size_t caplen[MAX_LIT];
    int ncap = 0;
    const char *cur = s;

    if (len[0] == 0 || strncmp(cur, lit[0], len[0]) != 0) return 0;
    cur += len[0];

    for (int i = 1; i < n; i++) {
        if (len[i] == 0) return 0;
        const char *hit = 0;
        const char *h = cur;
        while ((h = strstr(h, lit[i])) != 0) {
            if (i == n - 1 && !ends_wild) {
                if (h[len[i]] == 0) { hit = h; break; }
            } else {
                hit = h;
                break;
            }
            h++;
        }
        if (!hit) return 0;
        cap[ncap] = cur;
        caplen[ncap] = (size_t)(hit - cur);
        ncap++;
        cur = hit + len[i];
    }

    if (ends_wild) {
        cap[ncap] = cur;
        caplen[ncap] = strlen(cur);
        ncap++;
    } else if (*cur != 0) {
        return 0;
    }

    /* 按模板拼接 */
    size_t o = 0;
    int ci = 0;
    for (const char *z = zh; *z; z++) {
        if (*z == W) {
            if (ci >= ncap) break;
            const char *cc = cap[ci];
            size_t l = caplen[ci];
            /* 中文标点/空格后不要再跟空格 */
            int strip = (o > 0 && g_out[o - 1] == ' ');
            if (o >= 3 && memcmp(g_out + o - 3, "\xef\xbc\x8c", 3) == 0) strip = 1; /* ， */
            if (o >= 3 && memcmp(g_out + o - 3, "\xef\xbc\x9a", 3) == 0) strip = 1; /* ： */
            if (o >= 3 && memcmp(g_out + o - 3, "\xef\xbc\x88", 3) == 0) strip = 1; /* （ */
            if (strip) {
                while (l > 0 && *cc == ' ') { cc++; l--; }
            }
            if (o + l >= OUT_MAX) l = OUT_MAX - 1 - o;
            memcpy(g_out + o, cc, l);
            o += l;
            ci++;
        } else {
            if (o + 1 >= OUT_MAX) break;
            g_out[o++] = *z;
        }
    }
    g_out[o] = 0;
    return 1;
}

/* 返回译文（静态缓冲区），没有对应译文返回 0 */
static const char *lookup(const char *raw)
{
    if (!raw || !*raw) return 0;

    /* 去掉首尾空白（换行、空格、制表） */
    const char *b = raw;
    while (*b == '\n' || *b == '\r' || *b == ' ' || *b == '\t') b++;
    size_t l = strlen(b);
    while (l > 0) {
        char c = b[l - 1];
        if (c == '\n' || c == '\r' || c == ' ' || c == '\t') l--;
        else break;
    }
    if (l == 0 || l >= OUT_MAX) return 0;
    memcpy(g_trim, b, l);
    g_trim[l] = 0;

    /* 纯英文才处理，避免无谓开销 */
    int has_letter = 0;
    for (size_t i = 0; i < l; i++) {
        char c = g_trim[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) { has_letter = 1; break; }
    }
    if (!has_letter) return 0;

    for (int i = 0; i < kZhTableCount; i++) {
        const char *en = kZhTable[i][0];
        const char *zh = kZhTable[i][1];
        if (strchr(en, W)) continue;
        if (strcmp(en, g_trim) == 0) {
            strncpy(g_out, zh, OUT_MAX - 1);
            g_out[OUT_MAX - 1] = 0;
            return g_out;
        }
    }
    for (int i = 0; i < kZhTableCount; i++) {
        const char *en = kZhTable[i][0];
        if (!strchr(en, W)) continue;
        if (build_translation(en, kZhTable[i][1], g_trim)) return g_out;
    }
    return 0;
}

/* 把 NSString 换成译文，没有译文返回原对象 */
static ID tr(ID text)
{
    if (!text) return text;
    if (!s_utf8) return text;
    if (!objc_msgSend(text, s_responds, s_utf8)) return text;

    const char *u = (const char *)objc_msgSend(text, s_utf8);
    const char *z = lookup(u);
    if (!z) return text;

    ID cls = objc_getClass("NSString");
    if (!cls) return text;
    ID s = objc_msgSend(cls, s_strWithUTF8, z);
    return s ? s : text;
}

/* ---------------------------------------------------------------- 方法替换 */

static void swizzle(const char *clsname, const char *selname, IMP repl, IMP *orig, int meta)
{
    ID cls = objc_getClass(clsname);
    if (!cls) return;
    MTHD m = meta ? class_getClassMethod(cls, sel_registerName(selname))
                  : class_getInstanceMethod(cls, sel_registerName(selname));
    if (!m) return;
    IMP old = method_setImplementation(m, repl);
    if (orig && old) *orig = old;
}

/* -[UILabel setText:] */
static IMP o_labelSetText;
static void h_labelSetText(ID self, SEL _cmd, ID text)
{
    ((void (*)(ID, SEL, ID))o_labelSetText)(self, _cmd, tr(text));
}

/* -[UITextView setText:] */
static IMP o_textViewSetText;
static void h_textViewSetText(ID self, SEL _cmd, ID text)
{
    ((void (*)(ID, SEL, ID))o_textViewSetText)(self, _cmd, tr(text));
}

/* -[UIButton setTitle:forState:] */
static IMP o_buttonSetTitle;
static void h_buttonSetTitle(ID self, SEL _cmd, ID title, unsigned long state)
{
    ((void (*)(ID, SEL, ID, unsigned long))o_buttonSetTitle)(self, _cmd, tr(title), state);
}

/* -[UIViewController setTitle:] / -[UINavigationItem setTitle:] / -[UITabBarItem setTitle:] */
static IMP o_vcSetTitle;
static void h_vcSetTitle(ID self, SEL _cmd, ID title)
{
    ((void (*)(ID, SEL, ID))o_vcSetTitle)(self, _cmd, tr(title));
}
static IMP o_navSetTitle;
static void h_navSetTitle(ID self, SEL _cmd, ID title)
{
    ((void (*)(ID, SEL, ID))o_navSetTitle)(self, _cmd, tr(title));
}
static IMP o_tabItemSetTitle;
static void h_tabItemSetTitle(ID self, SEL _cmd, ID title)
{
    ((void (*)(ID, SEL, ID))o_tabItemSetTitle)(self, _cmd, tr(title));
}

/* -[UITabBarItem initWithTitle:image:tag:] */
static IMP o_tabInit;
static ID h_tabInit(ID self, SEL _cmd, ID title, ID image, long tag)
{
    return ((ID (*)(ID, SEL, ID, ID, long))o_tabInit)(self, _cmd, tr(title), image, tag);
}

/* -[UIBarButtonItem initWithTitle:style:target:action:] */
static IMP o_barInit;
static ID h_barInit(ID self, SEL _cmd, ID title, long style, ID target, SEL action)
{
    return ((ID (*)(ID, SEL, ID, long, ID, SEL))o_barInit)(self, _cmd, tr(title), style, target, action);
}

/* -[UIListContentConfiguration setText:] / setSecondaryText: */
static IMP o_listText;
static void h_listText(ID self, SEL _cmd, ID text)
{
    ((void (*)(ID, SEL, ID))o_listText)(self, _cmd, tr(text));
}
static IMP o_listSubText;
static void h_listSubText(ID self, SEL _cmd, ID text)
{
    ((void (*)(ID, SEL, ID))o_listSubText)(self, _cmd, tr(text));
}

/* -[UIAlertController setTitle:] / setMessage: */
static IMP o_alertTitle;
static void h_alertTitle(ID self, SEL _cmd, ID text)
{
    ((void (*)(ID, SEL, ID))o_alertTitle)(self, _cmd, tr(text));
}
static IMP o_alertMessage;
static void h_alertMessage(ID self, SEL _cmd, ID text)
{
    ((void (*)(ID, SEL, ID))o_alertMessage)(self, _cmd, tr(text));
}

/* +[UIAlertController alertControllerWithTitle:message:preferredStyle:] */
static IMP o_alertCreate;
static ID h_alertCreate(ID self, SEL _cmd, ID title, ID message, long style)
{
    return ((ID (*)(ID, SEL, ID, ID, long))o_alertCreate)(self, _cmd, tr(title), tr(message), style);
}

/* +[UIAlertAction actionWithTitle:style:handler:] */
static IMP o_actionCreate;
static ID h_actionCreate(ID self, SEL _cmd, ID title, long style, ID handler)
{
    return ((ID (*)(ID, SEL, ID, long, ID))o_actionCreate)(self, _cmd, tr(title), style, handler);
}

/* ------------------------------------------------ CFUserNotification（启动提示） */

typedef const void *CFTypeRef;
typedef const void *CFStringRef;
typedef const void *CFDictionaryRef;
typedef void *CFMutableDictionaryRef;
typedef void *CFAllocatorRef;

static unsigned long (*p_CFGetTypeID)(CFTypeRef);
static unsigned long (*p_CFDictionaryGetTypeID)(void);
static unsigned long (*p_CFStringGetTypeID)(void);
static CFMutableDictionaryRef (*p_CFDictionaryCreateMutableCopy)(CFAllocatorRef, long, CFDictionaryRef);
static CFTypeRef (*p_CFDictionaryGetValue)(CFDictionaryRef, const void *);
static void (*p_CFDictionarySetValue)(CFMutableDictionaryRef, const void *, const void *);
static CFStringRef (*p_CFStringCreateWithCString)(CFAllocatorRef, const char *, unsigned);
static int (*p_CFStringGetCString)(CFStringRef, char *, long, unsigned);
static void (*p_CFRelease)(CFTypeRef);

static CFTypeRef (*f_userNotification)(CFAllocatorRef, double, unsigned long, int *, CFDictionaryRef);

static CFStringRef cfstr(const char *s)
{
    if (!p_CFStringCreateWithCString) return 0;
    return p_CFStringCreateWithCString(0, s, 0x08000100 /* UTF-8 */);
}

static void fix_notification_dict(CFMutableDictionaryRef dict)
{
    static const char *keys[] = {
        "AlertHeader", "AlertMessage", "AlertTitle",
        "DefaultButtonTitle", "AlternateButtonTitle", "OtherButtonTitle", 0
    };
    char buf[OUT_MAX];
    for (int i = 0; keys[i]; i++) {
        CFStringRef k = cfstr(keys[i]);
        if (!k) return;
        CFTypeRef v = p_CFDictionaryGetValue(dict, k);
        if (v && p_CFGetTypeID(v) == p_CFStringGetTypeID()) {
            if (p_CFStringGetCString((CFStringRef)v, buf, (long)sizeof(buf), 0x08000100)) {
                const char *z = lookup(buf);
                if (z) {
                    CFStringRef nv = cfstr(z);
                    if (nv) {
                        p_CFDictionarySetValue(dict, k, nv);
                        p_CFRelease(nv);
                    }
                }
            }
        }
        p_CFRelease(k);
    }
}

static CFTypeRef h_userNotification(CFAllocatorRef alloc, double timeout, unsigned long flags,
                                    int *error, CFDictionaryRef dict)
{
    CFMutableDictionaryRef copy = 0;
    if (dict && p_CFGetTypeID && p_CFDictionaryGetTypeID &&
        p_CFGetTypeID(dict) == p_CFDictionaryGetTypeID()) {
        copy = p_CFDictionaryCreateMutableCopy(0, 0, dict);
        if (copy) fix_notification_dict(copy);
    }
    CFTypeRef r = f_userNotification(alloc, timeout, flags, error, copy ? copy : dict);
    if (copy) p_CFRelease(copy);
    return r;
}

/* ---------------------------------------------------------------- 安装 */

static void install_cf(void)
{
#define RESOLVE(v, n) v = (void *)dlsym(MY_RTLD_DEFAULT, n)
    RESOLVE(p_CFGetTypeID, "CFGetTypeID");
    RESOLVE(p_CFDictionaryGetTypeID, "CFDictionaryGetTypeID");
    RESOLVE(p_CFStringGetTypeID, "CFStringGetTypeID");
    RESOLVE(p_CFDictionaryCreateMutableCopy, "CFDictionaryCreateMutableCopy");
    RESOLVE(p_CFDictionaryGetValue, "CFDictionaryGetValue");
    RESOLVE(p_CFDictionarySetValue, "CFDictionarySetValue");
    RESOLVE(p_CFStringCreateWithCString, "CFStringCreateWithCString");
    RESOLVE(p_CFStringGetCString, "CFStringGetCString");
    RESOLVE(p_CFRelease, "CFRelease");
#undef RESOLVE
    if (!p_CFGetTypeID || !p_CFDictionaryCreateMutableCopy || !p_CFStringGetCString) return;

    void (*hookfn)(void *, void *, void **) =
        (void (*)(void *, void *, void **))dlsym(MY_RTLD_DEFAULT, "MSHookFunction");
    if (!hookfn) {
        void *lh = dlopen("/usr/lib/libellekit.dylib", RTLD_LAZY);
        if (!lh) lh = dlopen("/usr/lib/libsubstrate.dylib", RTLD_LAZY);
        if (lh) {
            hookfn = (void (*)(void *, void *, void **))dlsym(lh, "MSHookFunction");
            if (!hookfn) hookfn = (void (*)(void *, void *, void **))dlsym(MY_RTLD_DEFAULT, "MSHookFunction");
        }
    }
    if (!hookfn) return;

    void *sym = dlsym(MY_RTLD_DEFAULT, "CFUserNotificationCreate");
    if (!sym) return;
    void *old = 0;
    hookfn(sym, (void *)h_userNotification, &old);
    f_userNotification = (CFTypeRef (*)(CFAllocatorRef, double, unsigned long, int *, CFDictionaryRef))old;
    if (!f_userNotification) return;
}

#ifndef ENCORE_ZH_NO_INIT
__attribute__((constructor)) static void encorelitezh_init(void)
{
    s_utf8 = sel_registerName("UTF8String");
    s_responds = sel_registerName("respondsToSelector:");
    s_strWithUTF8 = sel_registerName("stringWithUTF8String:");

    swizzle("UILabel", "setText:", (IMP)h_labelSetText, &o_labelSetText, 0);
    swizzle("UITextView", "setText:", (IMP)h_textViewSetText, &o_textViewSetText, 0);
    swizzle("UIButton", "setTitle:forState:", (IMP)h_buttonSetTitle, &o_buttonSetTitle, 0);
    swizzle("UIViewController", "setTitle:", (IMP)h_vcSetTitle, &o_vcSetTitle, 0);
    swizzle("UINavigationItem", "setTitle:", (IMP)h_navSetTitle, &o_navSetTitle, 0);
    swizzle("UITabBarItem", "setTitle:", (IMP)h_tabItemSetTitle, &o_tabItemSetTitle, 0);
    swizzle("UITabBarItem", "initWithTitle:image:tag:", (IMP)h_tabInit, &o_tabInit, 0);
    swizzle("UIBarButtonItem", "initWithTitle:style:target:action:", (IMP)h_barInit, &o_barInit, 0);
    swizzle("UIListContentConfiguration", "setText:", (IMP)h_listText, &o_listText, 0);
    swizzle("UIListContentConfiguration", "setSecondaryText:", (IMP)h_listSubText, &o_listSubText, 0);
    swizzle("UIAlertController", "setTitle:", (IMP)h_alertTitle, &o_alertTitle, 0);
    swizzle("UIAlertController", "setMessage:", (IMP)h_alertMessage, &o_alertMessage, 0);
    swizzle("UIAlertController", "alertControllerWithTitle:message:preferredStyle:", (IMP)h_alertCreate, &o_alertCreate, 1);
    swizzle("UIAlertAction", "actionWithTitle:style:handler:", (IMP)h_actionCreate, &o_actionCreate, 1);

    install_cf();
}
#endif
