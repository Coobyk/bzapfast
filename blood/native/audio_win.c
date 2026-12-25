// Windows audio capture and playback for ZapFast's call pipeline: 16-bit PCM
// through the winmm waveIn/waveOut API. Each handle owns one device stream
// and blocks until its buffer is filled (input) or played (output).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct ZapAudio {
    bool input;
    bool opened;
    HWAVEIN recorder;
    HWAVEOUT player;
} ZapAudio;

uint8_t *zapfast_audio_open(uint32_t rate, uint32_t channels, bool input) {
    if (rate == 0 || channels == 0 || channels > 8) {
        return NULL;
    }
    ZapAudio *audio = (ZapAudio *)calloc(1, sizeof(ZapAudio));
    if (audio == NULL) {
        return NULL;
    }
    WAVEFORMATEX format;
    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = (WORD)channels;
    format.nSamplesPerSec = (DWORD)rate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = (WORD)(channels * 2);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    audio->input = input;
    MMRESULT result;
    if (input) {
        result = waveInOpen(&audio->recorder, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    } else {
        result = waveOutOpen(&audio->player, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    }
    if (result != MMSYSERR_NOERROR) {
        free(audio);
        return NULL;
    }
    audio->opened = true;
    return (uint8_t *)audio;
}

int32_t zapfast_audio_read(uint8_t *handle, uint8_t *data, size_t bytes) {
    ZapAudio *audio = (ZapAudio *)handle;
    if (audio == NULL || !audio->opened || !audio->input || data == NULL) {
        return -1;
    }
    if (bytes == 0) {
        return 0;
    }
    WAVEHDR header;
    memset(&header, 0, sizeof(header));
    header.lpData = (LPSTR)data;
    header.dwBufferLength = (DWORD)bytes;
    if (waveInPrepareHeader(audio->recorder, &header, sizeof(header)) != MMSYSERR_NOERROR) {
        return -1;
    }
    if (waveInAddBuffer(audio->recorder, &header, sizeof(header)) != MMSYSERR_NOERROR) {
        waveInUnprepareHeader(audio->recorder, &header, sizeof(header));
        return -1;
    }
    if (waveInStart(audio->recorder) != MMSYSERR_NOERROR) {
        waveInUnprepareHeader(audio->recorder, &header, sizeof(header));
        return -1;
    }
    while ((header.dwFlags & WHDR_DONE) == 0) {
        Sleep(1);
    }
    waveInUnprepareHeader(audio->recorder, &header, sizeof(header));
    return (int32_t)bytes;
}

int32_t zapfast_audio_write(uint8_t *handle, const uint8_t *data, size_t bytes) {
    ZapAudio *audio = (ZapAudio *)handle;
    if (audio == NULL || !audio->opened || audio->input || data == NULL) {
        return -1;
    }
    if (bytes == 0) {
        return 0;
    }
    uint8_t *copy = (uint8_t *)malloc(bytes);
    if (copy == NULL) {
        return -1;
    }
    memcpy(copy, data, bytes);
    WAVEHDR header;
    memset(&header, 0, sizeof(header));
    header.lpData = (LPSTR)copy;
    header.dwBufferLength = (DWORD)bytes;
    if (waveOutPrepareHeader(audio->player, &header, sizeof(header)) != MMSYSERR_NOERROR) {
        free(copy);
        return -1;
    }
    if (waveOutWrite(audio->player, &header, sizeof(header)) != MMSYSERR_NOERROR) {
        waveOutUnprepareHeader(audio->player, &header, sizeof(header));
        free(copy);
        return -1;
    }
    while ((header.dwFlags & WHDR_DONE) == 0) {
        Sleep(1);
    }
    waveOutUnprepareHeader(audio->player, &header, sizeof(header));
    free(copy);
    return (int32_t)bytes;
}

void zapfast_audio_close(uint8_t *handle) {
    ZapAudio *audio = (ZapAudio *)handle;
    if (audio == NULL) {
        return;
    }
    if (audio->opened) {
        if (audio->input) {
            waveInReset(audio->recorder);
            waveInClose(audio->recorder);
        } else {
            waveOutReset(audio->player);
            waveOutClose(audio->player);
        }
    }
    free(audio);
}