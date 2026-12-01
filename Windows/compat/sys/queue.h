#pragma once
/* Singly linked tail queues used by libebur128 on systems without sys/queue.h. */
#define STAILQ_HEAD(name,type) struct name { struct type *first; struct type **tail; }
#define STAILQ_ENTRY(type) struct { struct type *next; }
#define STAILQ_FIRST(head) ((head)->first)
#define STAILQ_EMPTY(head) ((head)->first == NULL)
#define STAILQ_INIT(head) do { (head)->first = NULL; (head)->tail = &(head)->first; } while (0)
#define STAILQ_INSERT_TAIL(head,item,field) do { (item)->field.next = NULL; \
    *(head)->tail = (item); (head)->tail = &(item)->field.next; } while (0)
#define STAILQ_REMOVE_HEAD(head,field) do { (head)->first = (head)->first->field.next; \
    if (!(head)->first) (head)->tail = &(head)->first; } while (0)
#define STAILQ_FOREACH(item,head,field) for ((item)=(head)->first; (item); (item)=(item)->field.next)
