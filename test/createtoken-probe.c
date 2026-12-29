/* What NtCreateToken makes of owner, primary group, label and elevation type.
 * On Windows run as SYSTEM: a temporary account gets SeCreateTokenPrivilege and is
 * impersonated; the account and its right are removed at the end. "direct": use the caller. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <objbase.h>
#include <winternl.h>
#include <ntsecapi.h>
#include <lm.h>
#include <sddl.h>
#include <wtsapi32.h>
#include <stdio.h>

typedef NTSTATUS (NTAPI *create_t)(HANDLE*,ACCESS_MASK,OBJECT_ATTRIBUTES*,TOKEN_TYPE,LUID*,LARGE_INTEGER*,TOKEN_USER*,
    TOKEN_GROUPS*,TOKEN_PRIVILEGES*,TOKEN_OWNER*,TOKEN_PRIMARY_GROUP*,TOKEN_DEFAULT_DACL*,TOKEN_SOURCE*);
static create_t pNtCreateToken;
static LUID auth_id;
#define DEF (SE_GROUP_ENABLED|SE_GROUP_ENABLED_BY_DEFAULT)
struct grp { const char *sid; DWORD attr; };

static PSID S(const char *s) { PSID p = NULL; if (!ConvertStringSidToSidA(s, &p)) printf("bad sid %s\n", s); return p; }
static void show(HANDLE t, const char *what, TOKEN_INFORMATION_CLASS c)
{
    BYTE b[4096]; DWORD n; char *s = NULL;
    if (!GetTokenInformation(t, c, b, c == TokenElevation ? 4 : sizeof(b), &n)) { printf(" %s=err%lu", what, GetLastError()); return; }
    if (c == TokenElevationType || c == TokenElevation) printf(" %s=%lu", what, *(DWORD*)b);
    else if (c == TokenGroups) { TOKEN_GROUPS *g = (void*)b; DWORD i; printf(" %s=", what);
        for (i = 0; i < g->GroupCount; i++) { ConvertSidToStringSidA(g->Groups[i].Sid, &s); printf("%s:%lx,", s, g->Groups[i].Attributes); } }
    else { ConvertSidToStringSidA(*(PSID*)b, &s); printf(" %s=%s", what, s); }
}
static void run(const char *name, const char *user, const struct grp *g, int n, const char *own, const char *prim, const char *const *privs)
{
    BYTE gb[1024], pb[1024]; TOKEN_GROUPS *tg = (void*)gb; TOKEN_PRIVILEGES *tp = (void*)pb;
    TOKEN_USER u = {{ S(user), 0 }}; TOKEN_OWNER o = { S(own) }; TOKEN_PRIMARY_GROUP p = { S(prim) };
    TOKEN_SOURCE src = { "probe" }; LARGE_INTEGER exp; OBJECT_ATTRIBUTES a; HANDLE t = 0; NTSTATUS st; int i;
    exp.QuadPart = 0x7fffffffffffffffLL;
    tg->GroupCount = n;
    for (i = 0; i < n; i++) { tg->Groups[i].Sid = S(g[i].sid); tg->Groups[i].Attributes = g[i].attr; }
    for (tp->PrivilegeCount = 0; privs && *privs; privs++)
        if (LookupPrivilegeValueA(NULL, *privs, &tp->Privileges[tp->PrivilegeCount].Luid))
            tp->Privileges[tp->PrivilegeCount++].Attributes = SE_PRIVILEGE_ENABLED | SE_PRIVILEGE_ENABLED_BY_DEFAULT;
    InitializeObjectAttributes(&a, NULL, 0, 0, NULL);
    st = pNtCreateToken(&t, TOKEN_ALL_ACCESS, &a, TokenPrimary, &auth_id, &exp, &u, tg, tp, &o, &p, NULL, &src);
    printf("%s: %08lx", name, (ULONG)st);
    if (!st) { show(t, "type", TokenElevationType); show(t, "elevated", TokenElevation); show(t, "owner", TokenOwner);
        show(t, "primary", TokenPrimaryGroup); show(t, "label", TokenIntegrityLevel); show(t, "groups", TokenGroups); CloseHandle(t); }
    printf("\n");
}
#define SYS "S-1-5-18"
#define ADM "S-1-5-32-544"
#define GST "S-1-5-32-546"
#define USR "S-1-5-32-545"
#define OTHER "S-1-5-21-1-2-3-1001"
static void tests(void)
{
    static const char *const cr[] = { "SeCreateTokenPrivilege", 0 }, *const dbg[] = { "SeDebugPrivilege", "SeTcbPrivilege", 0 },
        *const chg[] = { "SeChangeNotifyPrivilege", 0 };
    struct grp g1[] = {{GST, DEF|SE_GROUP_OWNER}}, g2[] = {{ADM, DEF|SE_GROUP_OWNER},{"S-1-1-0", DEF|SE_GROUP_MANDATORY},
        {"S-1-5-11", DEF|SE_GROUP_MANDATORY},{"S-1-16-16384", 0x60}}, g3[] = {{GST, DEF}}, g4[] = {{ADM, SE_GROUP_USE_FOR_DENY_ONLY}},
        g5[] = {{ADM, DEF|SE_GROUP_OWNER}}, g6[] = {{USR, DEF},{"S-1-16-4096", 0x60}};
    run("guests,create-priv", SYS, g1, 1, SYS, GST, cr);
    run("guests,no-priv", SYS, g1, 1, SYS, GST, NULL);
    run("guests,changenotify", SYS, g1, 1, SYS, GST, chg);
    run("primary=user", SYS, g1, 1, SYS, SYS, cr);
    run("system-service", SYS, g2, 4, ADM, SYS, dbg);
    run("system-service,owner=user", SYS, g2, 4, SYS, SYS, dbg);
    run("admins,no-priv", SYS, g5, 1, ADM, SYS, NULL);
    run("admins-deny-only", SYS, g4, 1, SYS, SYS, NULL);
    run("owner=guests", SYS, g1, 1, GST, SYS, NULL);
    run("owner=guests-not-ownable", SYS, g3, 1, GST, SYS, NULL);
    run("owner=absent", SYS, g1, 1, ADM, SYS, NULL);
    run("primary=absent", SYS, g1, 1, SYS, ADM, NULL);
    run("other-user", OTHER, g3, 1, OTHER, OTHER, NULL);
    run("other-user,debug", OTHER, g3, 1, OTHER, OTHER, dbg);
    run("other-user,low", OTHER, g6, 2, OTHER, USR, chg);
}
/* the same token in the logon sessions of a split administrator's two tokens, and SYSTEM's */
static LUID sessions[3]; static int have[3];
static void find_sessions(void)
{
    HANDLE u; TOKEN_LINKED_TOKEN l; TOKEN_STATISTICS st; DWORD n;
    LUID sys = {0x3e7, 0};
    sessions[2] = sys; have[2] = 1;
    if (!WTSQueryUserToken(WTSGetActiveConsoleSessionId(), &u)) { printf("no user session %lu\n", GetLastError()); return; }
    show(u, "console user: type", TokenElevationType);
    if ((have[0] = GetTokenInformation(u, TokenStatistics, &st, sizeof(st), &n))) sessions[0] = st.AuthenticationId;
    if (GetTokenInformation(u, TokenLinkedToken, &l, sizeof(l), &n))
    {
        show(l.LinkedToken, "linked: type", TokenElevationType);
        if ((have[1] = GetTokenInformation(l.LinkedToken, TokenStatistics, &st, sizeof(st), &n))) sessions[1] = st.AuthenticationId;
        CloseHandle(l.LinkedToken);
    }
    printf("\n"); CloseHandle(u);
}
static void session_tests(void)
{
    static const char *const names[] = { "limited", "full", "system" };
    struct grp g[] = {{GST, DEF}}, a[] = {{ADM, DEF|SE_GROUP_OWNER}}; char buf[64]; int i;
    for (i = 0; i < 3; i++)
    {
        if (!have[i]) continue;
        auth_id = sessions[i];
        sprintf(buf, "session %s,guests", names[i]); run(buf, SYS, g, 1, SYS, SYS, NULL);
        sprintf(buf, "session %s,admins", names[i]); run(buf, SYS, a, 1, SYS, SYS, NULL);
    }
}
/* which privileges and groups make TokenIsElevated 1 */
static void elevating(void)
{
    BYTE gb[256]; TOKEN_GROUPS *tg = (void*)gb; TOKEN_PRIVILEGES tp = { 1 }; TOKEN_USER u = {{ S(OTHER), 0 }}; TOKEN_OWNER o = { u.User.Sid };
    TOKEN_PRIMARY_GROUP p = { u.User.Sid }; TOKEN_SOURCE src = { "probe" }; LARGE_INTEGER exp; OBJECT_ATTRIBUTES a; HANDLE t; DWORD v, n; char nm[64], *s; int i, en;
    static const DWORD rids[] = {544,545,546,547,548,549,550,551,552,554,555,556,557,558,559,560,561,562,568,569,573,574,575,576,577,578,579,580,581,583};
    static const DWORD dom[] = {512,513,514,515,516,517,518,519,520,521,522,525,526,527,498,553};
    exp.QuadPart = 0x7fffffffffffffffLL; InitializeObjectAttributes(&a, NULL, 0, 0, NULL);
    tg->GroupCount = 1; tg->Groups[0].Sid = S(GST); tg->Groups[0].Attributes = DEF;
    for (en = 1; en >= 0; en--)
    {
        printf("elevating privileges (%s):", en ? "enabled" : "disabled");
        for (i = 2; i <= 36; i++)
        {
            tp.Privileges[0].Luid.LowPart = i; tp.Privileges[0].Luid.HighPart = 0; tp.Privileges[0].Attributes = en ? 3 : 0;
            if (pNtCreateToken(&t, TOKEN_ALL_ACCESS, &a, TokenPrimary, &auth_id, &exp, &u, tg, &tp, &o, &p, NULL, &src)) { printf(" [%d fails]", i); continue; }
            v = 0; GetTokenInformation(t, TokenElevation, &v, 4, &n); n = sizeof(nm); LookupPrivilegeNameA(NULL, &tp.Privileges[0].Luid, nm, &n);
            if (v) printf(" %d=%s", i, nm); CloseHandle(t);
        }
        printf("\n");
    }
    tp.PrivilegeCount = 0;
    for (en = 1; en >= 0; en--)
    {
        printf("elevating groups (%s):", en ? "enabled" : "not enabled");
        for (i = 0; i < ARRAYSIZE(rids) + ARRAYSIZE(dom); i++)
        {
            char b[64]; if (i < ARRAYSIZE(rids)) sprintf(b, "S-1-5-32-%lu", rids[i]); else sprintf(b, "S-1-5-21-1-2-3-%lu", dom[i-ARRAYSIZE(rids)]);
            tg->Groups[0].Sid = S(b); tg->Groups[0].Attributes = en ? DEF : 0;
            if (pNtCreateToken(&t, TOKEN_ALL_ACCESS, &a, TokenPrimary, &auth_id, &exp, &u, tg, &tp, &o, &p, NULL, &src)) { printf(" [%s fails]", b); continue; }
            v = 0; GetTokenInformation(t, TokenElevation, &v, 4, &n); if (v) printf(" %s", b); CloseHandle(t);
        }
        printf("\n");
    }
    (void)s;
}
int main(int argc, char **argv)
{
    static WCHAR name[] = L"tokprobe", right[] = L"SeCreateTokenPrivilege"; WCHAR pw[40];
    LSA_UNICODE_STRING r = { sizeof(right) - 2, sizeof(right), right }; LSA_OBJECT_ATTRIBUTES oa = { sizeof(oa) };
    USER_INFO_1 ui = {0}; BYTE sid[128]; WCHAR dom[256]; DWORD ns = sizeof(sid), nd = 256, n; SID_NAME_USE use;
    LSA_HANDLE pol = 0; HANDLE t = 0, tt = 0; TOKEN_PRIVILEGES tp = { 1 }; TOKEN_STATISTICS st; NTSTATUS s; GUID g; int ok = 0;
    BOOL direct = argc > 1;
    setvbuf(stdout, NULL, _IONBF, 0);
    pNtCreateToken = (create_t)GetProcAddress(GetModuleHandleA("ntdll"), "NtCreateToken");
    if (!direct)
    {
        find_sessions();
        CoCreateGuid(&g); wsprintfW(pw, L"Aa1!%08x%04x%04x%02x%02x", g.Data1, g.Data2, g.Data3, g.Data4[6], g.Data4[7]);
        ui.usri1_name = name; ui.usri1_password = pw; ui.usri1_priv = USER_PRIV_USER; ui.usri1_flags = UF_SCRIPT;
        if ((n = NetUserAdd(NULL, 1, (BYTE*)&ui, NULL))) { printf("NetUserAdd %lu\n", n); return 1; }
        LookupAccountNameW(NULL, name, sid, &ns, dom, &nd, &use);
        s = LsaOpenPolicy(NULL, &oa, POLICY_ALL_ACCESS, &pol); if (s) printf("LsaOpenPolicy %08lx\n", (ULONG)s);
        s = LsaAddAccountRights(pol, sid, &r, 1); if (s) printf("LsaAddAccountRights %08lx\n", (ULONG)s);
        if (!LogonUserW(name, L".", pw, LOGON32_LOGON_NETWORK, LOGON32_PROVIDER_DEFAULT, &t)) printf("LogonUser %lu\n", GetLastError());
        else if (!DuplicateTokenEx(t, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &tt)) printf("dup %lu\n", GetLastError());
    }
    else OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &tt);
    if (tt)
    {
        LookupPrivilegeValueW(NULL, right, &tp.Privileges[0].Luid); tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(tt, FALSE, &tp, 0, NULL, NULL); if (GetLastError()) printf("adjust %lu\n", GetLastError());
        GetTokenInformation(tt, TokenStatistics, &st, sizeof(st), &n); auth_id = st.AuthenticationId;
        if (direct) { LUID sys = {0x3e7, 0}; auth_id = sys; }   /* a session that is always there */
        ok = direct || SetThreadToken(NULL, tt);
        if (ok) { tests(); elevating(); if (!direct) session_tests(); }
        RevertToSelf();
    }
    if (!direct)
    {
        s = LsaRemoveAccountRights(pol, sid, TRUE, NULL, 0); printf("cleanup: rights %08lx", (ULONG)s);
        printf(" user %lu\n", (ULONG)NetUserDel(NULL, name));
    }
    return 0;
}
