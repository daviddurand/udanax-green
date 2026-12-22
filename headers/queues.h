/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
#ifndef XU_QUEUES_H
#define XU_QUEUES_H

/*

    Queue definitions

*/

/*  General purpose queue  */

struct queue {
    struct queue *qnext, /* Next item in queue */
        *qprev;          /* Previous item in queue */
};

/*  Queue macros  */

#define qempty(x) (qnext((struct queue *)(x), (struct queue *)(x)) == NULL)

/*  Queue functions  */

typedef int Boolean;

void qinit(struct queue *qhead);
void qinsert(struct queue *qhead, struct queue *object);
void qpush(struct queue *qhead, struct queue *object);
struct queue *qremove(struct queue *qhead);
struct queue *qnext(struct queue *qthis, struct queue *qhead);
struct queue *qdchain(struct queue *qitem);
int qlength(struct queue *qhead);
Boolean qvalid(struct queue *qhead);

#endif /* XU_QUEUES_H */
