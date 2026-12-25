// macOS audio capture and playback for ZapFast's call pipeline: 16-bit PCM
// through AudioToolbox's AudioQueue API. Capture callbacks append into a
// bounded ring that blocking reads drain; playback queues buffers into the
// output queue and waits until a buffer is free.
#include <AudioToolbox/AudioToolbox.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ZAP_QUEUE_BUFFERS 3
#define ZAP_RING_SECONDS 2

typedef struct ZapAudio {
    bool input;
    bool running;
    bool started;
    AudioQueueRef queue;
    AudioQueueBufferRef buffers[ZAP_QUEUE_BUFFERS];
    int in_use[ZAP_QUEUE_BUFFERS];
    uint32_t buffer_bytes;
    unsigned char *ring;
    size_t ring_capacity;
    size_t ring_head;
    size_t ring_length;
    pthread_mutex_t lock;
    pthread_cond_t cond;
} ZapAudio;

static void zap_capture_callback(
    void *user_data,
    AudioQueueRef queue,
    AudioQueueBufferRef buffer,
    const AudioTimeStamp *start_time,
    UInt32 packet_count,
    const AudioStreamPacketDescription *packets
) {
    (void)start_time;
    (void)packet_count;
    (void)packets;
    ZapAudio *audio = (ZapAudio *)user_data;
    size_t length = buffer->mAudioDataByteSize;
    const unsigned char *source = (const unsigned char *)buffer->mAudioData;
    pthread_mutex_lock(&audio->lock);
    if (audio->running) {
        for (size_t i = 0; i < length; i++) {
            if (audio->ring_length == audio->ring_capacity) {
                audio->ring_head = (audio->ring_head + 1) % audio->ring_capacity;
                audio->ring_length--;
            }
            size_t at = (audio->ring_head + audio->ring_length) % audio->ring_capacity;
            audio->ring[at] = source[i];
            audio->ring_length++;
        }
        pthread_cond_broadcast(&audio->cond);
    }
    pthread_mutex_unlock(&audio->lock);
    if (audio->running) {
        AudioQueueEnqueueBuffer(queue, buffer, 0, NULL);
    }
}

static void zap_playback_callback(void *user_data, AudioQueueRef queue, AudioQueueBufferRef buffer) {
    (void)queue;
    ZapAudio *audio = (ZapAudio *)user_data;
    pthread_mutex_lock(&audio->lock);
    for (int i = 0; i < ZAP_QUEUE_BUFFERS; i++) {
        if (audio->buffers[i] == buffer) {
            audio->in_use[i] = 0;
        }
    }
    pthread_cond_broadcast(&audio->cond);
    pthread_mutex_unlock(&audio->lock);
}

static uint32_t zap_buffer_bytes(uint32_t rate, uint32_t channels) {
    uint32_t bytes = (rate / 50) * channels * 2;
    if (bytes < 640) {
        bytes = 640;
    }
    return bytes;
}

static void zap_release(ZapAudio *audio) {
    if (audio == NULL) {
        return;
    }
    audio->running = false;
    if (audio->queue != NULL) {
        AudioQueueStop(audio->queue, true);
        AudioQueueDispose(audio->queue, true);
    }
    pthread_mutex_destroy(&audio->lock);
    pthread_cond_destroy(&audio->cond);
    free(audio->ring);
    free(audio);
}

static void zap_fail(ZapAudio *audio) {
    if (audio == NULL) {
        return;
    }
    audio->running = false;
    if (audio->queue != NULL) {
        AudioQueueDispose(audio->queue, true);
        audio->queue = NULL;
    }
    pthread_mutex_destroy(&audio->lock);
    pthread_cond_destroy(&audio->cond);
    free(audio->ring);
    free(audio);
}

uint8_t *zapfast_audio_open(uint32_t rate, uint32_t channels, bool input) {
    if (rate == 0 || channels == 0 || channels > 8) {
        return NULL;
    }
    ZapAudio *audio = (ZapAudio *)calloc(1, sizeof(ZapAudio));
    if (audio == NULL) {
        return NULL;
    }
    if (pthread_mutex_init(&audio->lock, NULL) != 0) {
        free(audio);
        return NULL;
    }
    if (pthread_cond_init(&audio->cond, NULL) != 0) {
        pthread_mutex_destroy(&audio->lock);
        free(audio);
        return NULL;
    }
    audio->input = input;
    audio->buffer_bytes = zap_buffer_bytes(rate, channels);
    AudioStreamBasicDescription format;
    memset(&format, 0, sizeof(format));
    format.mSampleRate = (Float64)rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    format.mFramesPerPacket = 1;
    format.mChannelsPerFrame = channels;
    format.mBitsPerChannel = 16;
    format.mBytesPerFrame = channels * 2;
    format.mBytesPerPacket = channels * 2;
    if (input) {
        OSStatus status = AudioQueueNewInput(
            &format,
            zap_capture_callback,
            audio,
            NULL,
            NULL,
            0,
            &audio->queue
        );
        if (status != noErr) {
            zap_fail(audio);
            return NULL;
        }
        audio->ring_capacity = (size_t)rate * (size_t)channels * 2 * ZAP_RING_SECONDS;
        audio->ring = (unsigned char *)calloc(1, audio->ring_capacity);
        if (audio->ring == NULL) {
            zap_fail(audio);
            return NULL;
        }
        for (int i = 0; i < ZAP_QUEUE_BUFFERS; i++) {
            if (AudioQueueAllocateBuffer(audio->queue, audio->buffer_bytes, &audio->buffers[i]) != noErr) {
                zap_fail(audio);
                return NULL;
            }
            audio->buffers[i]->mAudioDataByteSize = audio->buffer_bytes;
            AudioQueueEnqueueBuffer(audio->queue, audio->buffers[i], 0, NULL);
        }
        audio->running = true;
        if (AudioQueueStart(audio->queue, NULL) != noErr) {
            zap_fail(audio);
            return NULL;
        }
    } else {
        OSStatus status = AudioQueueNewOutput(
            &format,
            zap_playback_callback,
            audio,
            NULL,
            NULL,
            0,
            &audio->queue
        );
        if (status != noErr) {
            zap_fail(audio);
            return NULL;
        }
        for (int i = 0; i < ZAP_QUEUE_BUFFERS; i++) {
            if (AudioQueueAllocateBuffer(audio->queue, audio->buffer_bytes, &audio->buffers[i]) != noErr) {
                zap_fail(audio);
                return NULL;
            }
            audio->in_use[i] = 0;
        }
        audio->running = true;
    }
    return (uint8_t *)audio;
}

int32_t zapfast_audio_read(uint8_t *handle, uint8_t *data, size_t bytes) {
    ZapAudio *audio = (ZapAudio *)handle;
    if (audio == NULL || !audio->input || audio->ring == NULL || data == NULL) {
        return -1;
    }
    if (bytes == 0) {
        return 0;
    }
    if (bytes > audio->ring_capacity) {
        return -1;
    }
    pthread_mutex_lock(&audio->lock);
    while (audio->ring_length < bytes && audio->running) {
        pthread_cond_wait(&audio->cond, &audio->lock);
    }
    if (audio->ring_length < bytes) {
        pthread_mutex_unlock(&audio->lock);
        return -1;
    }
    for (size_t i = 0; i < bytes; i++) {
        data[i] = audio->ring[(audio->ring_head + i) % audio->ring_capacity];
    }
    audio->ring_head = (audio->ring_head + bytes) % audio->ring_capacity;
    audio->ring_length -= bytes;
    pthread_mutex_unlock(&audio->lock);
    return (int32_t)bytes;
}

int32_t zapfast_audio_write(uint8_t *handle, const uint8_t *source, size_t bytes) {
    ZapAudio *audio = (ZapAudio *)handle;
    if (audio == NULL || audio->input || audio->queue == NULL || source == NULL) {
        return -1;
    }
    if (bytes == 0) {
        return 0;
    }
    size_t sent = 0;
    while (sent < bytes) {
        size_t chunk = bytes - sent;
        if (chunk > audio->buffer_bytes) {
            chunk = audio->buffer_bytes;
        }
        int slot = -1;
        pthread_mutex_lock(&audio->lock);
        while (slot < 0 && audio->running) {
            for (int i = 0; i < ZAP_QUEUE_BUFFERS; i++) {
                if (!audio->in_use[i]) {
                    slot = i;
                    audio->in_use[i] = 1;
                    break;
                }
            }
            if (slot < 0) {
                pthread_cond_wait(&audio->cond, &audio->lock);
            }
        }
        pthread_mutex_unlock(&audio->lock);
        if (slot < 0) {
            return -1;
        }
        AudioQueueBufferRef buffer = audio->buffers[slot];
        memcpy(buffer->mAudioData, source + sent, chunk);
        buffer->mAudioDataByteSize = (UInt32)chunk;
        if (AudioQueueEnqueueBuffer(audio->queue, buffer, 0, NULL) != noErr) {
            return -1;
        }
        if (!audio->started) {
            if (AudioQueueStart(audio->queue, NULL) != noErr) {
                return -1;
            }
            audio->started = true;
        }
        sent += chunk;
    }
    return (int32_t)bytes;
}

void zapfast_audio_close(uint8_t *handle) {
    zap_release((ZapAudio *)handle);
}