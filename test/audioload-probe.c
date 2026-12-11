/* audioload-probe: a steady tone through a shared, event-driven render stream, as a
 * player writes it, for the audio-under-load gate (test/audioload-gate.sh).
 *
 *   audioload-probe.exe SECONDS [plain|mmcss]
 *   audioload-probe.exe SECONDS spin
 *
 * plain: the render thread at normal priority; mmcss: it joins the "Pro Audio" task
 * (AvSetMmThreadCharacteristics), as audio engines do. The stream's buffer is 20 ms.
 * Prints, once at the end:
 *   WAKES n        periods the thread was woken for
 *   EMPTY n        wakes that found the buffer empty (the engine had run dry: a gap)
 *   LATE n         wakes more than 15 ms after the one before
 *   MAXGAP ms      the longest time between two wakes
 * The tone is 1 kHz at half scale, continuous across buffers, so a recording of the
 * device shows every gap.
 *
 * spin: two time-critical threads, one after the other, each keep a CPU for SECONDS / 2
 * without blocking, as a broken program's might; prints SPUN n and DONE when the
 * process survived both (a host realtime thread past its CPU time limit is ended with
 * the whole process unless it is put back to normal scheduling).
 */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#define FAIL(what, hr) do { printf("ERROR %s 0x%08lx\n", what, (unsigned long)(hr)); return 1; } while (0)

static DWORD WINAPI spin_thread(void *arg)
{
    DWORD ms = (DWORD)(ULONG_PTR)arg, start;
    volatile unsigned int n = 0;

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    start = GetTickCount();
    while (GetTickCount() - start < ms) n++;
    return 0;
}

static int spin(int seconds)
{
    int i;

    for (i = 0; i < 2; i++)
    {
        HANDLE thread = CreateThread(NULL, 0, spin_thread, (void *)(ULONG_PTR)(seconds * 500), 0, NULL);
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
        printf("SPUN %d\n", i + 1);
        fflush(stdout);
    }
    printf("DONE\n");
    return 0;
}

int main(int argc, char **argv)
{
    int seconds = argc > 1 ? atoi(argv[1]) : 10;
    BOOL mmcss = argc > 2 && !strcmp(argv[2], "mmcss");
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device;
    IAudioClient *client;
    IAudioRenderClient *render;
    WAVEFORMATEX *fmt;
    UINT32 frames, padding, wakes = 0, empty = 0, late = 0, ch;
    LARGE_INTEGER freq, now, last, end;
    double phase = 0, step, maxgap = 0;
    HANDLE event, task = NULL;
    DWORD task_index = 0;
    HRESULT hr;
    BOOL is_float;

    if (argc > 2 && !strcmp(argv[2], "spin")) return spin(seconds);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    if (FAILED(hr)) FAIL("enumerator", hr);
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    if (FAILED(hr)) FAIL("endpoint", hr);
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    if (FAILED(hr)) FAIL("activate", hr);
    hr = IAudioClient_GetMixFormat(client, &fmt);
    if (FAILED(hr)) FAIL("mixformat", hr);
    is_float = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
               (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->wBitsPerSample == 32);
    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                 200000, 0, fmt, NULL);
    if (FAILED(hr)) FAIL("initialize", hr);
    event = CreateEventW(NULL, FALSE, FALSE, NULL);
    IAudioClient_SetEventHandle(client, event);
    IAudioClient_GetBufferSize(client, &frames);
    hr = IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&render);
    if (FAILED(hr)) FAIL("render", hr);
    step = 2 * 3.14159265358979 * 1000.0 / fmt->nSamplesPerSec;
    if (mmcss && !(task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index)))
        FAIL("mmcss", GetLastError());

    QueryPerformanceFrequency(&freq);
    hr = IAudioClient_Start(client);
    if (FAILED(hr)) FAIL("start", hr);
    QueryPerformanceCounter(&last);
    end.QuadPart = last.QuadPart + freq.QuadPart * seconds;
    for (;;)
    {
        UINT32 avail, i;
        BYTE *data;
        double gap;

        if (WaitForSingleObject(event, 2000) != WAIT_OBJECT_0) FAIL("wait", GetLastError());
        QueryPerformanceCounter(&now);
        if (now.QuadPart >= end.QuadPart) break;
        gap = (now.QuadPart - last.QuadPart) * 1000.0 / freq.QuadPart;
        last = now;
        if (wakes++ > 5)  /* the first wakes fill the buffer */
        {
            if (gap > maxgap) maxgap = gap;
            if (gap > 15) late++;
        }
        IAudioClient_GetCurrentPadding(client, &padding);
        if (!padding && wakes > 5) empty++;
        avail = frames - padding;
        if (!avail) continue;
        if (FAILED(IAudioRenderClient_GetBuffer(render, avail, &data))) continue;
        for (i = 0; i < avail; i++, phase += step)
        {
            double v = 0.5 * sin(phase);
            for (ch = 0; ch < fmt->nChannels; ch++)
            {
                if (is_float) ((float *)data)[i * fmt->nChannels + ch] = (float)v;
                else ((short *)data)[i * fmt->nChannels + ch] = (short)(v * 32767);
            }
        }
        if (phase > 2 * 3.14159265358979 * 1000) phase = fmod(phase, 2 * 3.14159265358979);
        IAudioRenderClient_ReleaseBuffer(render, avail, 0);
    }
    IAudioClient_Stop(client);
    if (task) AvRevertMmThreadCharacteristics(task);
    printf("BUFFER %u frames at %lu Hz, %s\n", frames, fmt->nSamplesPerSec, mmcss ? "Pro Audio" : "normal priority");
    printf("WAKES %u\nEMPTY %u\nLATE %u\nMAXGAP %.1f\nDONE\n", wakes, empty, late, maxgap);
    return 0;
}
