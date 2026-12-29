#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHUNK_SIZE 4096
#define MAX_FILES 100

struct encoded {
  char *data;
  size_t len;
};

struct task {
  const char *data;
  size_t len;
  struct encoded enc;
  bool done;
};

struct task tasks[(1 << 30) / CHUNK_SIZE + MAX_FILES];
int task_cnt = 0;
int task_nxt = 0;
bool submit_done = false;

const char *map_addr[MAX_FILES];
size_t map_size[MAX_FILES];
int map_cnt = 0;

struct encoded run_length_encoding(const char *str, size_t len) {
  if (len == 0)
    return (struct encoded){.data = NULL, .len = 0};

  // Initialized the return value
  struct encoded rtn;
  // The size of encoded data will not exceed two times the original one
  rtn.data = malloc(sizeof(char) * len * 2);
  if (rtn.data == NULL)
    return (struct encoded){.data = NULL, .len = 0};

  // Iterate over the string, and construct the encoded data
  unsigned char ptr = str[0];
  size_t cnt = 0;
  size_t ii = 0;
  for (size_t i = 0; i < len; ++i) {
    if ((unsigned char)str[i] == ptr)
      ++cnt;
    else {
      rtn.data[ii] = ptr;
      rtn.data[ii + 1] = (unsigned char)cnt;
      ii = ii + 2;

      ptr = (unsigned char)str[i];
      cnt = 1;
    }
  }

  // Tail case
  rtn.data[ii] = ptr;
  rtn.data[ii + 1] = (unsigned char)cnt;

  rtn.len = ii + 2;

  return rtn;
}

// Idea: write during merge
void merge_encoded(const struct encoded *prev, struct encoded *curr) {
  if (prev->len == 0)
    return;

  // 1. Write out the prev->len - 2 bytes in prev->data to stdout
  fwrite(prev->data, 1, prev->len - 2, stdout);

  // 2. Merge -> end of prev & start of curr
  if (prev->data[prev->len - 2] == curr->data[0]) {
    curr->data[1] = (char)((unsigned char)prev->data[prev->len - 1] +
                           (unsigned char)curr->data[1]);
  } else {
    fwrite(prev->data + prev->len - 2, 1, 2, stdout);
  }
}

/* Idea: two producer-consumer relationships
 *  1. Worker threads wait for the next task to be submitted. The main thread
 *     is the producer and the worker threads are the consumers.
 *  2. After a worker thread finishes encoding, it marks the task as done and
 *     wakes up the main thread.
 */

pthread_mutex_t task_lock =
    PTHREAD_MUTEX_INITIALIZER; // Protect task_nxt、task_cnt、submit_done
pthread_cond_t task_available =
    PTHREAD_COND_INITIALIZER; // Threads wait for tasks submission
pthread_mutex_t done_lock =
    PTHREAD_MUTEX_INITIALIZER; // Protect task_queue[i].done
pthread_cond_t task_done =
    PTHREAD_COND_INITIALIZER; // Main thread waits for tasks to be completed

void *worker(void *arg) {
  (void)arg;

  while (1) {
    int task_idx;

    pthread_mutex_lock(&task_lock);
    while (task_nxt == task_cnt && !submit_done) {
      pthread_cond_wait(&task_available, &task_lock);
    }
    // No more jobs submission
    if (task_nxt == task_cnt) {
      pthread_mutex_unlock(&task_lock);
      break;
    }
    // New task submitted
    task_idx = task_nxt;
    ++task_nxt;
    pthread_mutex_unlock(&task_lock);

    tasks[task_idx].enc =
        run_length_encoding(tasks[task_idx].data, tasks[task_idx].len);

    pthread_mutex_lock(&done_lock);
    tasks[task_idx].done = true;
    pthread_cond_signal(&task_done);
    pthread_mutex_unlock(&done_lock);
  }

  return NULL;
}

int main(int argc, char *argv[]) {
  struct encoded prev = {NULL, 0};
  int n_jobs = 1;

  // Capture the optional flag -> number of jobs
  int opt;
  while ((opt = getopt(argc, argv, "j:")) != -1) {
    switch (opt) {
    case 'j':
      n_jobs = atoi(optarg);
      break;
    default:
      fprintf(stderr, "Unidentified flags\n");
      exit(EXIT_FAILURE);
    }
  }

  // Create a thread pool
  pthread_t thread_pool[n_jobs];
  for (int i = 0; i < n_jobs; ++i) {
    pthread_create(&thread_pool[i], NULL, worker, NULL);
  }

  // Iterate over files
  for (int i = optind; i < argc; ++i) {
    // 1. Open the file
    const char *path = argv[i];
    int fd = open(path, O_RDONLY);
    if (fd == -1) {
      perror("File open failed");
      exit(EXIT_FAILURE);
    }

    // 2. Get the file size in bytes
    struct stat st;
    if (fstat(fd, &st) == -1) {
      perror("File stats failed!");
      exit(EXIT_FAILURE);
    }
    size_t size = st.st_size;
    if (size == 0) {
      close(fd);
      continue;
    }

    // 3. map the file into memory
    const char *data = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (data == MAP_FAILED) {
      perror("File mmap failed!");
      exit(EXIT_FAILURE);
    }
    map_addr[map_cnt] = data;
    map_size[map_cnt] = size;
    ++map_cnt;

    // 4. Close the file descriptor
    close(fd);

    // 5. Split the files into chunks and put them into the task queues
    for (size_t offset = 0; offset < size; offset += CHUNK_SIZE) {
      size_t task_len = size - offset < CHUNK_SIZE ? size - offset : CHUNK_SIZE;
      tasks[task_cnt] = (struct task){.data = data + offset, .len = task_len};

      pthread_mutex_lock(&task_lock);
      ++task_cnt;
      pthread_cond_signal(&task_available);
      pthread_mutex_unlock(&task_lock);
    }
  }

  // All tasks submitted
  pthread_mutex_lock(&task_lock);
  submit_done = true;
  pthread_cond_broadcast(&task_available);
  pthread_mutex_unlock(&task_lock);

  // Merge the head of current encoded with the tail of previous encoded
  for (int i = 0; i < task_cnt; ++i) {
    pthread_mutex_lock(&done_lock);
    while (!tasks[i].done)
      pthread_cond_wait(&task_done, &done_lock);
    pthread_mutex_unlock(&done_lock);

    merge_encoded(&prev, &tasks[i].enc);
    free(prev.data);
    prev = tasks[i].enc;
  }

  // Tail case
  if (prev.len > 0)
    fwrite(prev.data, 1, prev.len, stdout);
  free(prev.data);

  // Unmap the data
  for (int i = 0; i < map_cnt; ++i) {
    munmap((void *)map_addr[i], map_size[i]);
  }

  return 0;
}