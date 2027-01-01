// A single pending transfer owns read_map and the requested bank until
// publication. Other submits may draw, but cannot reuse either resource.
#include <pthread.h>
static pthread_t transfer_thread;
static pthread_mutex_t transfer_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t transfer_change=PTHREAD_COND_INITIALIZER;
static int transfer_async, transfer_stop, transfer_slot, transfer_bank, transfer_scene;

static VkResult transfer_copy(int frame,int bank,int scene) {
    VkResult result=p_vkWaitForFences(s_dev,1,&s_fence[frame],VK_TRUE,UINT64_MAX);
    if (result==VK_SUCCESS) {
        if (scene) memcpy(unity->scene[bank].vram,read_map,AC1_VRAM_BYTES);
        else if (!ac_bank_buffer(bank)) {
            if (ac_window_bytes) memcpy(ac_vk_window->pixels[bank],read_map,ac_window_bytes);
            else memcpy(unity->pixels[bank],read_map,AC1_BYTES);
        }
    }
    ac_copy_ok=result==VK_SUCCESS && !scene;
    if (ac_copy_ok) ac_note_picture();
    return result;
}
static void *transfer_loop(void *unused) {
    (void)unused;
    pthread_mutex_lock(&transfer_lock);
    for (;;) {
        while (!transfer_slot && !transfer_stop)
            pthread_cond_wait(&transfer_change,&transfer_lock);
        if (!transfer_slot) break;
        pthread_mutex_unlock(&transfer_lock);
        VkResult result=transfer_copy(transfer_slot-1,transfer_bank,transfer_scene);
        pthread_mutex_lock(&transfer_lock);
        __atomic_store_n(&unity->state,result==VK_SUCCESS ? AC1_READY : AC1_REPEAT,__ATOMIC_RELEASE);
        __atomic_store_n(&transfer_slot,0,__ATOMIC_RELEASE);
        ac_wake_channel(unity);
        pthread_cond_broadcast(&transfer_change);
    }
    pthread_mutex_unlock(&transfer_lock);
    return NULL;
}
static void transfer_drain(int frame) {
    pthread_mutex_lock(&transfer_lock);
    while (transfer_slot==frame+1)
        pthread_cond_wait(&transfer_change,&transfer_lock);
    pthread_mutex_unlock(&transfer_lock);
}
static void transfer_shutdown(void) {
    if (!transfer_async) return;
    pthread_mutex_lock(&transfer_lock);
    transfer_stop=1;
    pthread_cond_signal(&transfer_change);
    pthread_mutex_unlock(&transfer_lock);
    pthread_join(transfer_thread,NULL);
    transfer_async=transfer_stop=0;
}
