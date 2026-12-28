/* A thread's stack takes memory only where it was used, and reads as zeros below the start of the thread. */
#include <windows.h>
#include <psapi.h>
#include <stdio.h>

#define COUNT 64
static HANDLE stop;
static LONG started, dirty;

static DWORD WINAPI thread(void *arg)
{
    volatile char local = 0;
    InterlockedIncrement(&started);
    WaitForSingleObject(stop, INFINITE);
    /* from a page under what this function and the wait used */
    const char *top = (const char *)((ULONG_PTR)&local & ~(ULONG_PTR)0xfff) - 0x8000, *p;
    MEMORY_BASIC_INFORMATION info;
    for (p = top; p > top - 0xc0000; p -= 0x1000)
    {
        if (!VirtualQuery(p, &info, sizeof(info)) || info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))) continue;
        for (int i = 0; i < 0x1000; i++) if (p[i]) { InterlockedIncrement(&dirty); return local; }
    }
    return local;
}

static SIZE_T working_set(void)
{
    PROCESS_MEMORY_COUNTERS counters = { sizeof(counters) };
    GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters));
    return counters.WorkingSetSize;
}

int main(void)
{
    HANDLE threads[COUNT];
    SIZE_T before, after;
    int i, failed = 0;

    stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    /* the first thread loads what threads need */
    CloseHandle(CreateThread(NULL, 0, thread, NULL, 0, NULL));
    while (started < 1) Sleep(10);
    Sleep(200);
    before = working_set();
    for (i = 0; i < COUNT; i++) threads[i] = CreateThread(NULL, 0, thread, NULL, 0, NULL);
    while (started < COUNT + 1) Sleep(10);
    Sleep(200);
    after = working_set();
    printf("%d waiting threads take %u KB each\n", COUNT, (unsigned)((after - before) / COUNT / 1024));
    if (!before || after - before > (SIZE_T)COUNT * 256 * 1024) { printf("FAIL  a thread takes its whole stack\n"); failed = 1; }
    else printf("ok    a thread takes only the stack it uses\n");
    SetEvent(stop);
    WaitForMultipleObjects(COUNT, threads, TRUE, 20000);
    if (dirty) { printf("FAIL  %ld stacks were not zero below the thread's start\n", dirty); failed = 1; }
    else printf("ok    an unused stack reads as zeros\n");
    printf("RESULT: %s\n", failed ? "FAIL" : "PASS");
    return failed;
}
