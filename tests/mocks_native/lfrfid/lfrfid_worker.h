#pragma once
#include <toolbox/protocols/protocol_dict.h>
typedef struct LFRFIDWorker LFRFIDWorker;
typedef enum {LFRFIDWorkerReadTypeASKOnly, LFRFIDWorkerReadTypeASK134} LFRFIDWorkerReadType;
typedef enum {
    LFRFIDWorkerReadSenseStart,
    LFRFIDWorkerReadSenseEnd,
    LFRFIDWorkerReadSenseCardStart,
    LFRFIDWorkerReadSenseCardEnd,
    LFRFIDWorkerReadStartASK,
    LFRFIDWorkerReadStartPSK,
    LFRFIDWorkerReadDone,
} LFRFIDWorkerReadResult;
typedef void (*LFRFIDWorkerReadCallback)(LFRFIDWorkerReadResult, ProtocolId, void*);
LFRFIDWorker* lfrfid_worker_alloc(ProtocolDict* dict);
void lfrfid_worker_free(LFRFIDWorker* worker);
void lfrfid_worker_start_thread(LFRFIDWorker* worker);
void lfrfid_worker_stop_thread(LFRFIDWorker* worker);
void lfrfid_worker_read_start(LFRFIDWorker* worker, LFRFIDWorkerReadType type, LFRFIDWorkerReadCallback callback, void* context);
void lfrfid_worker_stop(LFRFIDWorker* worker);
