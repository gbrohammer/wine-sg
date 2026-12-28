/* audioidle-probe: streams that a program stopped and kept cost no thread, and play again.
 *
 * Prints: "threads BASE PLAYING IDLE", "again N" (of the streams started again after they went
 * idle, how many signal their event and move on), "edge N BAD" (stop and start again around the
 * time a stream goes idle; BAD of N had no events afterwards).
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <tlhelp32.h>
#include <stdio.h>
#define COUNT 12
static IAudioClient *ac[COUNT]; static IAudioRenderClient *rc[COUNT]; static IAudioClock *clk[COUNT]; static HANDLE ev[COUNT];
static int threads(void)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); THREADENTRY32 e = { sizeof(e) }; int n = 0; BOOL ok;
    for (ok = Thread32First(snap, &e); ok; ok = Thread32Next(snap, &e)) n += e.th32OwnerProcessID == GetCurrentProcessId();
    CloseHandle(snap); return n;
}
static int events(int i, DWORD ms)
{
    DWORD end = GetTickCount() + ms; int n = 0; UINT32 size, pad; BYTE *data;
    IAudioClient_GetBufferSize(ac[i], &size);
    while ((int)(end - GetTickCount()) > 0) if (!WaitForSingleObject(ev[i], 50)) {
        n++;
        if (SUCCEEDED(IAudioClient_GetCurrentPadding(ac[i], &pad)) && size > pad && SUCCEEDED(IAudioRenderClient_GetBuffer(rc[i], size - pad, &data)))
            IAudioRenderClient_ReleaseBuffer(rc[i], size - pad, AUDCLNT_BUFFERFLAGS_SILENT);
    }
    return n;
}
int main(void)
{
    IMMDeviceEnumerator *mmde; IMMDevice *dev; WAVEFORMATEX *fmt; int i, base, playing, idle, good = 0, bad = 0; UINT64 p0, p1;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&mmde);
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(mmde, eRender, eConsole, &dev))) { printf("no device\n"); return 1; }
    for (i = 0; i < COUNT; i++) {
        IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac[i]);
        IAudioClient_GetMixFormat(ac[i], &fmt);
        if (FAILED(IAudioClient_Initialize(ac[i], AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 500000, 0, fmt, NULL))) { printf("init failed\n"); return 1; }
        IAudioClient_SetEventHandle(ac[i], ev[i] = CreateEventW(NULL, FALSE, FALSE, NULL));
        IAudioClient_GetService(ac[i], &IID_IAudioRenderClient, (void **)&rc[i]); IAudioClient_GetService(ac[i], &IID_IAudioClock, (void **)&clk[i]);
    }
    Sleep(300); base = threads();
    for (i = 0; i < COUNT; i++) IAudioClient_Start(ac[i]);
    Sleep(300); playing = threads();
    for (i = 0; i < COUNT; i++) IAudioClient_Stop(ac[i]);
    Sleep(1500); idle = threads();
    printf("threads %d %d %d\n", base, playing, idle);
    for (i = 0; i < COUNT; i++) {
        int n; ResetEvent(ev[i]); IAudioClock_GetPosition(clk[i], &p0, NULL);
        if (IAudioClient_Start(ac[i]) != S_OK) continue;
        n = events(i, 400); IAudioClock_GetPosition(clk[i], &p1, NULL); IAudioClient_Stop(ac[i]);
        if (n >= 10 && p1 > p0) good++; else printf("stream %d: %d events, position %+d\n", i, n, (int)(p1 - p0));
    }
    printf("again %d\n", good);
    for (i = 0; i < 40; i++) {
        IAudioClient_Start(ac[0]); if (events(0, 100) < 3) bad++;
        IAudioClient_Stop(ac[0]); Sleep(150 + i * 8);
    }
    printf("edge %d %d\n", i, bad);
    for (i = 0; i < COUNT; i++) { IAudioClock_Release(clk[i]); IAudioRenderClient_Release(rc[i]); IAudioClient_Release(ac[i]); }
    printf("released\n"); fflush(stdout);
    return 0;
}
