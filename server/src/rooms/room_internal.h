#ifndef NIHONQUIZ_ROOM_INTERNAL_H
#define NIHONQUIZ_ROOM_INTERNAL_H

#include "rooms.h"
#include "../exam/exam_internal.h"

extern const char *const room_status_names[3];
AppErrorCode room_created_response_fits(const RoomDetails *);
AppErrorCode room_started_response_fits(const ExamState *);

#endif
