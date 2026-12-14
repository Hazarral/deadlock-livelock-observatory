#ifndef RESOURCE_H
#define RESOURCE_H

#include <pthread.h>

//owner_thread_id is supplied by the managers later

typedef struct Resource {
    int resource_id;
    pthread_mutex_t mutex;
    int owner_thread_id;
} Resource;

Resource* create_resource(int id);
int destroy_resource(Resource* resource);
int lock(Resource* resource);
int unlock(Resource* resource);
//lock, but give up with ETIMEDOUT after timeout_ms
int lock_timed(Resource* resource, int timeout_ms);

#endif // RESOURCE_H
