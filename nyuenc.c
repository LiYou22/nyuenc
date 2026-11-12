#include <fcntl.h>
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
  const char* data;
  size_t len;
  struct encoded enc;
};

struct task task_queue[(1 << 30) / CHUNK_SIZE + MAX_FILES];
int task_cnt = 0;

const char* map_addr[MAX_FILES];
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

int main(int argc, char *argv[]) {
  struct encoded prev = {NULL, 0};
  int jobs = 0;

  // Capture the optional flag -> number of jobs
  int opt;
  while ((opt = getopt(argc, argv, "j:")) != -1) {
    switch (opt) {
    case 'j':
      jobs = atoi(optarg);
      break;
    default:
      fprintf(stderr, "Unidentified flags\n");
      exit(EXIT_FAILURE);
    }
  }

  (void) jobs;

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
        task_queue[task_cnt] = (struct task) {.data= data + offset, .len = task_len};
        ++task_cnt;
    }
  }

  // Merge the head of current encoded with the tail of previous encoded
  for (int i = 0; i < task_cnt; ++i) {
    task_queue[i].enc = run_length_encoding(task_queue[i].data, task_queue[i].len);
    if (task_queue[i].enc.data == NULL) {
        perror("Malloc failed!");
        exit(EXIT_FAILURE);
    }
    merge_encoded(&prev, &task_queue[i].enc);
    free(prev.data);
    prev = task_queue[i].enc;
  }

  // Tail case
  if (prev.len > 0) fwrite(prev.data, 1, prev.len, stdout);
  free(prev.data);

  // Unmap the data
  for (int i = 0; i < map_cnt; ++i) {
    munmap((void*) map_addr[i], map_size[i]);
  }

  return 0;
}