#ifndef EDITOR_H
#define EDITOR_H

#include <stddef.h>
#include <stdint.h>

#include "ext4_inode.h"

typedef enum {
    EDIT_TARGET_SUPER = 1,
    EDIT_TARGET_INODE = 2,
} EditTarget;

typedef struct {
    bool set_volume_name;
    char volume_name[17];
    bool set_mount_count;
    uint16_t mount_count;
    bool set_max_mount_count;
    int16_t max_mount_count;
    bool set_check_interval;
    uint32_t check_interval;
} SuperEdit;

typedef struct {
    uint32_t inode_no;
    Ext4InodeEdit fields;
} InodeEdit;

typedef struct {
    EditTarget target;
    union {
        SuperEdit super;
        InodeEdit inode;
    } as;
} EditRequest;

typedef struct {
    bool success;
    bool backup_created;
    char backup_path[PATH_MAX];
    char message[256];
} EditResult;

int editor_apply(Ext4Context *ctx, const Ext4SuperView *super, const EditRequest *req, EditResult *result,
                 char *err, size_t err_size);

#endif
