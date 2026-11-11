CC = gcc
CFLAGS = -g -O2 -pedantic -std=gnu17 -Wall -Werror -Wextra -pthread
DEPFLAGS = -MMD -MP
LDFLAGS = -pthread
TARGET = nyuenc

SRCS = nyuenc.c
OBJS = $(SRCS:.c=.o)
DEPS = $(SRCS:.c=.d)

all : $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

%.o : %.c
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: clean all
clean:
	rm -f $(TARGET) $(OBJS) $(DEPS)

-include $(DEPS)
