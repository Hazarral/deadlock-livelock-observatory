//pthread_mutex_timedlock and clock_gettime are POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L
#include "resource.h"
#include "constants.h"

#include <stdlib.h>
#include <errno.h>
#include <time.h>

Resource* create_resource(int id) {
    //Create a resource pointer safely with initial owner_thread_id = UNINITIALIZED_OWNER_ID
    Resource* resource = malloc(sizeof(Resource));

    if (resource == NULL) {
        return NULL;
    }

    resource->resource_id = id;
    resource->owner_thread_id = UNINITIALIZED_OWNER_ID;

    //Failed to create mutex, safely free the allocated memory
    if (pthread_mutex_init(&resource->mutex, NULL) != 0) {
        //Freeing memory can never fail in normal situation
        //If it fails, something is terribly wrong with the program or hardware
        free(resource);
        return NULL;
    }

    return resource;
}

int destroy_resource(Resource* resource) {
    //freeing memory can never fail in normal situation
    //if it fails, something is terribly wrong with the program or hardware
    if (resource == NULL) {
        //Safe to do free(NULL), but the mutex needs handling
        return EINVAL;
    } 

    //Propagate the error up to the caller
    int result = pthread_mutex_destroy(&(resource->mutex));
    if (result != 0) {
        return result;
    }

    free(resource);
    return 0;
}

int lock(Resource* resource) {
    //A thread must acquire a mutex and lock before doing any work
    //It is basically preventing anyone else from accessing during work
    if (resource == NULL) {
        return EINVAL;
    }

    return pthread_mutex_lock(&(resource->mutex));
}

int unlock(Resource* resource) {
    //After work, a thread must unlock and return access to the resource
    if (resource == NULL) {
        return EINVAL;
    }

    return pthread_mutex_unlock(&(resource->mutex));
}

int lock_timed(Resource* resource, int timeout_ms) {
    if (resource == NULL || timeout_ms < 0) {
        return EINVAL;
    }

    //pthread_mutex_timedlock takes an absolute CLOCK_REALTIME deadline
    struct timespec deadline;
    if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) {
        return errno;
    }
    deadline.tv_sec += timeout_ms / 1000;
    deadline.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec++;
        deadline.tv_nsec -= 1000000000L;
    }

    return pthread_mutex_timedlock(&resource->mutex, &deadline);
}
