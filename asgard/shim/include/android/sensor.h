// Asgard OS shim: no sensor manager (ASensorManager_getInstanceForPackage returns NULL: the host's motion stays at rest)
#pragma once
#include <stdint.h>
#include <sys/types.h>
#include <android/looper.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ASensorManager ASensorManager;
typedef struct ASensorEventQueue ASensorEventQueue;
typedef struct ASensor ASensor;
typedef const ASensor *ASensorRef;
enum { ASENSOR_TYPE_ACCELEROMETER = 1, ASENSOR_TYPE_MAGNETIC_FIELD = 2, ASENSOR_TYPE_GYROSCOPE = 4 };
typedef struct ASensorVector { union { float v[3]; struct { float x, y, z; }; struct { float azimuth, pitch, roll; }; }; int8_t status; uint8_t reserved[3]; } ASensorVector;
typedef struct ASensorEvent {
    int32_t version, sensor, type, reserved0; int64_t timestamp;
    union { union { float data[16]; ASensorVector vector, acceleration, gyro, magnetic; }; union { uint64_t data[8]; } u64; };
    uint32_t flags; int32_t reserved1[3];
} ASensorEvent;
ASensorManager *ASensorManager_getInstanceForPackage(const char *pkg);
ASensorRef ASensorManager_getDefaultSensor(ASensorManager *m, int type);
ASensorEventQueue *ASensorManager_createEventQueue(ASensorManager *m, ALooper *l, int ident, ALooper_callbackFunc cb, void *data);
int ASensorManager_destroyEventQueue(ASensorManager *m, ASensorEventQueue *q);
int ASensorEventQueue_registerSensor(ASensorEventQueue *q, ASensorRef s, int32_t us, int64_t maxBatchReportLatencyUs);
int ASensorEventQueue_disableSensor(ASensorEventQueue *q, ASensorRef s);
ssize_t ASensorEventQueue_getEvents(ASensorEventQueue *q, ASensorEvent *events, size_t count);
#ifdef __cplusplus
}
#endif
