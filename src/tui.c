#include "tui.h"

#include <ctype.h>
#include <ncurses.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ext4_super.h"
#include "util.h"

#define UI_MAX_LINES 900
#define UI_LINE_LEN  512
#define MAX_SCAN_ENTRIES 16384U

typedef struct {
    char lines[UI_MAX_LINES][UI_LINE_LEN];
    size_t count;
} UiBuffer;

typedef struct {
    const char *label;
    const char *hint;
} MenuItem;

static void ui_clear(UiBuffer *ui) {
    ui->count = 0;
}

static void ui_add_line(UiBuffer *ui, const char *fmt, ...) {
    va_list ap;

    if (!ui || ui->count >= UI_MAX_LINES) {
        return;
    }

    va_start(ap, fmt);
    vsnprintf(ui->lines[ui->count], UI_LINE_LEN, fmt, ap);
    va_end(ap);
    ui->count++;
}

static WINDOW *create_centered_window(int req_h, int req_w, const char *title) {
    int rows;
    int cols;
    int h;
    int w;
    int y;
    int x;
    WINDOW *win;

    getmaxyx(stdscr, rows, cols);

    h = req_h;
    w = req_w;
    if (h > rows - 2) {
        h = rows - 2;
    }
    if (w > cols - 2) {
        w = cols - 2;
    }
    if (h < 10) {
        h = 10;
    }
    if (w < 40) {
        w = 40;
    }

    y = (rows - h) / 2;
    x = (cols - w) / 2;

    win = newwin(h, w, y, x);
    keypad(win, TRUE);
    box(win, 0, 0);
    if (title && *title) {
        mvwprintw(win, 0, 2, " %s ", title);
    }

    return win;
}

static void clear_background(void) {
    erase();
    refresh();
}

static void close_dialog_window(WINDOW *win) {
    if (!win) {
        return;
    }

    werase(win);
    wrefresh(win);
    delwin(win);
    clear_background();
}

static void draw_button(WINDOW *win, int y, int x, const char *label, bool active) {
    if (active) {
        wattron(win, A_REVERSE);
    }

    mvwprintw(win, y, x, "< %s >", label);

    if (active) {
        wattroff(win, A_REVERSE);
    }
}

static void draw_context_line(WINDOW *win, const Ext4Context *ctx, const Ext4SuperView *super, int y) {
    mvwprintw(win, y, 2, "Image: %s", ctx->image_path);
    mvwprintw(win, y + 1, 2, "Mode: %s  Block: %u  Inode size: %u",
              (ctx->write_enabled && !ctx->readonly_forced) ? "write" : "readonly",
              super->block_size,
              super->inode_size);
}

static int list_dialog(const char *title,
                       const char *subtitle,
                       const Ext4Context *ctx,
                       const Ext4SuperView *super,
                       const MenuItem *items,
                       size_t item_count,
                       int initial_selection) {
    WINDOW *win;
    int rows;
    int cols;
    int h = 24;
    int w = 94;
    int list_y;
    int list_h;
    int sel;
    int top = 0;
    int ch;

    if (!items || item_count == 0) {
        return -1;
    }

    if (initial_selection < 0) {
        initial_selection = 0;
    }
    if ((size_t)initial_selection >= item_count) {
        initial_selection = (int)item_count - 1;
    }

    sel = initial_selection;
    win = create_centered_window(h, w, title);
    getmaxyx(win, rows, cols);

    list_y = 5;
    list_h = rows - 10;
    if (list_h < 4) {
        list_h = 4;
    }

    while (1) {
        int i;

        clear_background();
        werase(win);
        box(win, 0, 0);
        mvwprintw(win, 0, 2, " %s ", title);

        if (ctx && super) {
            draw_context_line(win, ctx, super, 1);
        }

        if (subtitle && *subtitle) {
            mvwprintw(win, 3, 2, "%s", subtitle);
        }

        if (sel < top) {
            top = sel;
        }
        if (sel >= top + list_h) {
            top = sel - list_h + 1;
        }

        for (i = 0; i < list_h; i++) {
            int idx = top + i;
            if ((size_t)idx >= item_count) {
                break;
            }

            if (idx == sel) {
                wattron(win, A_REVERSE);
            }

            mvwprintw(win, list_y + i, 4, "%-28s", items[idx].label);
            mvwprintw(win, list_y + i, 34, "%s", items[idx].hint ? items[idx].hint : "");

            if (idx == sel) {
                wattroff(win, A_REVERSE);
            }
        }

        mvwhline(win, rows - 4, 1, ACS_HLINE, cols - 2);
        mvwprintw(win, rows - 2, 2, "Use Up/Down, Enter, Esc");

        wrefresh(win);
        ch = wgetch(win);

        if (ch == KEY_UP || ch == 'k' || ch == 'K') {
            if (sel > 0) {
                sel--;
            }
        } else if (ch == KEY_DOWN || ch == 'j' || ch == 'J') {
            if ((size_t)sel + 1 < item_count) {
                sel++;
            }
        } else if (ch == KEY_NPAGE) {
            sel += list_h;
            if ((size_t)sel >= item_count) {
                sel = (int)item_count - 1;
            }
        } else if (ch == KEY_PPAGE) {
            sel -= list_h;
            if (sel < 0) {
                sel = 0;
            }
        } else if (ch == '\n' || ch == KEY_ENTER || ch == 10 || ch == 13) {
            close_dialog_window(win);
            return sel;
        } else if (ch == 27 || ch == 'q' || ch == 'Q' || ch == KEY_F(10)) {
            close_dialog_window(win);
            return -1;
        }
    }
}

static void output_dialog(const char *title, const UiBuffer *ui) {
    WINDOW *win;
    int rows;
    int cols;
    int h = 26;
    int w = 100;
    int view_y;
    int view_h;
    int top = 0;
    int ch;

    win = create_centered_window(h, w, title);
    getmaxyx(win, rows, cols);

    view_y = 2;
    view_h = rows - 6;
    if (view_h < 4) {
        view_h = 4;
    }

    while (1) {
        int i;

        clear_background();
        werase(win);
        box(win, 0, 0);
        mvwprintw(win, 0, 2, " %s ", title);

        if (top < 0) {
            top = 0;
        }

        if (ui->count > 0 && (size_t)top > ui->count - 1) {
            top = (int)ui->count - 1;
        }

        for (i = 0; i < view_h; i++) {
            int idx = top + i;
            if ((size_t)idx >= ui->count) {
                break;
            }
            mvwprintw(win, view_y + i, 2, "%.*s", cols - 4, ui->lines[idx]);
        }

        mvwhline(win, rows - 4, 1, ACS_HLINE, cols - 2);
        draw_button(win, rows - 3, cols / 2 - 5, "Close", true);
        mvwprintw(win, rows - 2, 2, "Up/Down/PgUp/PgDn to scroll");
        if (ui->count > (size_t)view_h) {
            mvwprintw(win, rows - 2, cols - 26, "lines %d-%d/%zu",
                      top + 1,
                      (top + view_h < (int)ui->count) ? (top + view_h) : (int)ui->count,
                      ui->count);
        }

        wrefresh(win);
        ch = wgetch(win);

        if (ch == KEY_UP) {
            if (top > 0) {
                top--;
            }
        } else if (ch == KEY_DOWN) {
            if ((size_t)(top + view_h) < ui->count) {
                top++;
            }
        } else if (ch == KEY_NPAGE) {
            top += view_h;
            if ((size_t)(top + view_h) > ui->count) {
                top = (ui->count > (size_t)view_h) ? (int)(ui->count - (size_t)view_h) : 0;
            }
        } else if (ch == KEY_PPAGE) {
            top -= view_h;
            if (top < 0) {
                top = 0;
            }
        } else if (ch == '\n' || ch == KEY_ENTER || ch == 10 || ch == 13 ||
                   ch == 27 || ch == 'q' || ch == 'Q') {
            break;
        }
    }

    close_dialog_window(win);
}

static void message_dialog(const char *title, const char *message) {
    UiBuffer ui;
    ui_clear(&ui);
    ui_add_line(&ui, "%s", message ? message : "");
    output_dialog(title, &ui);
}

static int input_dialog(const char *title,
                        const char *label,
                        char *out,
                        size_t out_size,
                        const char *initial) {
    WINDOW *win;
    int rows;
    int cols;
    int h = 12;
    int w = 84;
    int button = 0;
    int ch;

    if (!out || out_size == 0) {
        return -1;
    }

    win = create_centered_window(h, w, title);
    getmaxyx(win, rows, cols);

    memset(out, 0, out_size);
    if (initial && *initial) {
        snprintf(out, out_size, "%s", initial);
    }

    while (1) {
        clear_background();
        werase(win);
        box(win, 0, 0);
        mvwprintw(win, 0, 2, " %s ", title);
        mvwprintw(win, 2, 2, "%s", label);

        mvwhline(win, 4, 2, ACS_HLINE, cols - 4);
        mvwhline(win, 6, 1, ACS_HLINE, cols - 2);

        mvwprintw(win, 5, 3, "%.*s", cols - 6, out);

        draw_button(win, rows - 3, cols / 2 - 15, "OK", button == 0);
        draw_button(win, rows - 3, cols / 2 + 2, "Cancel", button == 1);
        mvwprintw(win, rows - 2, 2, "Type text, then Enter. Tab/Left/Right choose button.");

        wrefresh(win);

        wmove(win, 5, 3);
        wclrtoeol(win);
        wrefresh(win);
        echo();
        curs_set(1);
        if (wgetnstr(win, out, (int)out_size - 1) == ERR) {
            noecho();
            curs_set(0);
            close_dialog_window(win);
            return -1;
        }
        noecho();
        curs_set(0);

        while (1) {
            clear_background();
            werase(win);
            box(win, 0, 0);
            mvwprintw(win, 0, 2, " %s ", title);
            mvwprintw(win, 2, 2, "%s", label);
            mvwhline(win, 4, 2, ACS_HLINE, cols - 4);
            mvwprintw(win, 5, 3, "%.*s", cols - 6, out);
            mvwhline(win, 6, 1, ACS_HLINE, cols - 2);
            draw_button(win, rows - 3, cols / 2 - 15, "OK", button == 0);
            draw_button(win, rows - 3, cols / 2 + 2, "Cancel", button == 1);
            mvwprintw(win, rows - 2, 2, "Enter to apply, Esc to cancel.");
            wrefresh(win);

            ch = wgetch(win);
            if (ch == '\t' || ch == KEY_LEFT || ch == KEY_RIGHT) {
                button = 1 - button;
            } else if (ch == '\n' || ch == KEY_ENTER || ch == 10 || ch == 13) {
                close_dialog_window(win);
                return button == 0 ? 0 : -1;
            } else if (ch == 27) {
                close_dialog_window(win);
                return -1;
            }
        }
    }
}

static int parse_i16(const char *text, int16_t *out) {
    char *end = NULL;
    long v;

    if (!text || !*text || !out) {
        return -1;
    }

    v = strtol(text, &end, 10);
    if (!end || *end != '\0' || v < -32768 || v > 32767) {
        return -1;
    }

    *out = (int16_t)v;
    return 0;
}

static void action_super(const Ext4SuperView *super) {
    UiBuffer ui;

    ui_clear(&ui);
    ui_add_line(&ui, "Superblock @ offset %llu", (unsigned long long)super->offset);
    ui_add_line(&ui, "volume_name        : %s", super->volume_name);
    ui_add_line(&ui, "block_size         : %u", super->block_size);
    ui_add_line(&ui, "blocks_count       : %llu", (unsigned long long)super->blocks_count);
    ui_add_line(&ui, "inodes_count       : %u", super->inodes_count);
    ui_add_line(&ui, "blocks_per_group   : %u", super->blocks_per_group);
    ui_add_line(&ui, "inodes_per_group   : %u", super->inodes_per_group);
    ui_add_line(&ui, "inode_size         : %u", super->inode_size);
    ui_add_line(&ui, "desc_size          : %u", super->desc_size);
    ui_add_line(&ui, "mount_count        : %u", super->mount_count);
    ui_add_line(&ui, "max_mount_count    : %d", super->max_mount_count);
    ui_add_line(&ui, "check_interval     : %u", super->check_interval);
    ui_add_line(&ui, "feature_compat     : 0x%08x", super->feature_compat);
    ui_add_line(&ui, "feature_incompat   : 0x%08x", super->feature_incompat);
    ui_add_line(&ui, "feature_ro_compat  : 0x%08x", super->feature_ro_compat);
    ui_add_line(&ui, "sparse_super       : %s", super->sparse_super ? "yes" : "no");
    ui_add_line(&ui, "is_64bit           : %s", super->is_64bit ? "yes" : "no");
    output_dialog("Superblock", &ui);
}

static void action_backups(const Ext4Context *ctx, const Ext4SuperView *super) {
    UiBuffer ui;
    uint64_t offsets[128];
    size_t n;
    size_t i;

    ui_clear(&ui);
    n = ext4_collect_backup_super_offsets(super, ctx->image_size, offsets, 128);
    ui_add_line(&ui, "Backup superblock candidates: %zu", n);

    for (i = 0; i < n; i++) {
        Ext4SuperView backup;
        char err[256];

        if (ext4_read_superblock(ctx, offsets[i], &backup, err, sizeof(err)) == 0) {
            ui_add_line(&ui, "off=%llu magic=0x%04x volume='%s' block=%u",
                        (unsigned long long)offsets[i],
                        backup.magic,
                        backup.volume_name,
                        backup.block_size);
        } else {
            ui_add_line(&ui, "off=%llu unreadable: %s", (unsigned long long)offsets[i], err);
        }
    }

    output_dialog("Backup Superblocks", &ui);
}

static void action_group(const Ext4Context *ctx, const Ext4SuperView *super) {
    UiBuffer ui;
    Ext4GroupDescView gd;
    char input[64];
    char err[256];
    uint32_t idx;

    if (input_dialog("Group Descriptor", "Group index:", input, sizeof(input), "0") != 0) {
        return;
    }

    if (str_to_u32(input, &idx) != 0) {
        message_dialog("Group Descriptor", "Invalid group index.");
        return;
    }

    if (ext4_read_group_desc(ctx, super, idx, &gd, err, sizeof(err)) != 0) {
        message_dialog("Group Descriptor", err);
        return;
    }

    ui_clear(&ui);
    ui_add_line(&ui, "Group %u", gd.group_index);
    ui_add_line(&ui, "desc_offset        : %llu", (unsigned long long)gd.offset);
    ui_add_line(&ui, "inode_table_block  : %llu", (unsigned long long)gd.inode_table_block);
    ui_add_line(&ui, "free_blocks_count  : %u", gd.free_blocks_count);
    ui_add_line(&ui, "free_inodes_count  : %u", gd.free_inodes_count);
    ui_add_line(&ui, "used_dirs_count    : %u", gd.used_dirs_count);
    output_dialog("Group Descriptor", &ui);
}

static void action_inode(const Ext4Context *ctx, const Ext4SuperView *super) {
    UiBuffer ui;
    Ext4InodeView inode;
    char input[64];
    char err[256];
    uint32_t inode_no;
    int i;

    if (input_dialog("Inode", "Inode number:", input, sizeof(input), "2") != 0) {
        return;
    }

    if (str_to_u32(input, &inode_no) != 0) {
        message_dialog("Inode", "Invalid inode number.");
        return;
    }

    if (ext4_read_inode(ctx, super, inode_no, &inode, err, sizeof(err)) != 0) {
        message_dialog("Inode", err);
        return;
    }

    ui_clear(&ui);
    ui_add_line(&ui, "Inode %u", inode.inode_no);
    ui_add_line(&ui, "mode               : 0%o", inode.mode);
    ui_add_line(&ui, "uid/gid            : %u/%u", inode.uid, inode.gid);
    ui_add_line(&ui, "size               : %llu", (unsigned long long)inode.size);
    ui_add_line(&ui, "atime              : %u", inode.atime);
    ui_add_line(&ui, "ctime              : %u", inode.ctime);
    ui_add_line(&ui, "mtime              : %u", inode.mtime);
    ui_add_line(&ui, "links_count        : %u", inode.links_count);
    ui_add_line(&ui, "flags              : 0x%08x", inode.flags);
    ui_add_line(&ui, "uses_extents       : %s", inode.uses_extents ? "yes" : "no");
    ui_add_line(&ui, "is_directory       : %s", inode.is_directory ? "yes" : "no");
    ui_add_line(&ui, "direct blocks:");
    for (i = 0; i < 12; i++) {
        ui_add_line(&ui, "  [%d] %u", i, inode.block[i]);
    }

    output_dialog("Inode", &ui);
}

static void action_ls(const Ext4Context *ctx, const Ext4SuperView *super) {
    UiBuffer ui;
    DirEntryView *entries;
    size_t count = 0;
    uint32_t inode_no = 2;
    char input[256];
    char err[256];
    size_t i;

    if (input_dialog("Directory Listing", "Target ('/' or '/path' or 'inode:N'):",
                     input, sizeof(input), "/") != 0) {
        return;
    }

    if (input[0] == '\0' || strcmp(input, "/") == 0) {
        inode_no = 2;
    } else if (strncmp(input, "inode:", 6) == 0) {
        if (str_to_u32(input + 6, &inode_no) != 0) {
            message_dialog("Directory Listing", "Invalid inode target.");
            return;
        }
    } else {
        if (ext4_lookup_path(ctx, super, input, &inode_no, err, sizeof(err)) != 0) {
            message_dialog("Directory Listing", err);
            return;
        }
    }

    entries = calloc(MAX_SCAN_ENTRIES, sizeof(*entries));
    if (!entries) {
        message_dialog("Directory Listing", "Out of memory.");
        return;
    }

    if (ext4_list_dir_entries(ctx, super, inode_no, entries, MAX_SCAN_ENTRIES,
                              &count, err, sizeof(err)) != 0) {
        free(entries);
        message_dialog("Directory Listing", err);
        return;
    }

    ui_clear(&ui);
    ui_add_line(&ui, "Directory inode %u, entries: %zu", inode_no, count);
    ui_add_line(&ui, "");
    for (i = 0; i < count; i++) {
        ui_add_line(&ui, "%-34s inode=%u type=%u rec_len=%u",
                    entries[i].name,
                    entries[i].inode,
                    entries[i].file_type,
                    entries[i].rec_len);
    }

    free(entries);
    output_dialog("Directory Listing", &ui);
}

static void action_find_path(const Ext4Context *ctx, const Ext4SuperView *super) {
    UiBuffer ui;
    char input[256];
    char err[256];
    uint32_t inode_no;

    if (input_dialog("Find By Path", "Absolute path:", input, sizeof(input), "/") != 0) {
        return;
    }

    if (input[0] != '/') {
        message_dialog("Find By Path", "Path must be absolute.");
        return;
    }

    if (ext4_lookup_path(ctx, super, input, &inode_no, err, sizeof(err)) != 0) {
        message_dialog("Find By Path", err);
        return;
    }

    ui_clear(&ui);
    ui_add_line(&ui, "Path: %s", input);
    ui_add_line(&ui, "Inode: %u", inode_no);
    output_dialog("Find By Path", &ui);
}

static void action_find_inode(const Ext4Context *ctx, const Ext4SuperView *super) {
    UiBuffer ui;
    char input[64];
    char path[1024];
    char err[256];
    uint32_t inode_no;

    if (input_dialog("Find By Inode", "Inode number:", input, sizeof(input), "2") != 0) {
        return;
    }

    if (str_to_u32(input, &inode_no) != 0) {
        message_dialog("Find By Inode", "Invalid inode number.");
        return;
    }

    if (ext4_find_by_inode(ctx, super, inode_no, path, sizeof(path), err, sizeof(err)) != 0) {
        message_dialog("Find By Inode", err);
        return;
    }

    ui_clear(&ui);
    ui_add_line(&ui, "Inode: %u", inode_no);
    ui_add_line(&ui, "Path: %s", path);
    output_dialog("Find By Inode", &ui);
}

static void action_find_name(const Ext4Context *ctx, const Ext4SuperView *super) {
    UiBuffer ui;
    char input[256];
    char path[1024];
    char err[256];
    uint32_t inode_no;

    if (input_dialog("Find By Name", "Entry name:", input, sizeof(input), "") != 0) {
        return;
    }

    if (input[0] == '\0') {
        message_dialog("Find By Name", "Name cannot be empty.");
        return;
    }

    if (ext4_find_by_name(ctx, super, input, &inode_no, path, sizeof(path), err, sizeof(err)) != 0) {
        message_dialog("Find By Name", err);
        return;
    }

    ui_clear(&ui);
    ui_add_line(&ui, "Name: %s", input);
    ui_add_line(&ui, "Inode: %u", inode_no);
    ui_add_line(&ui, "Path: %s", path);
    output_dialog("Find By Name", &ui);
}

static void action_edit_super(Ext4Context *ctx, Ext4SuperView *super) {
    const MenuItem fields[] = {
        { "volume", "Volume label (<=16 chars)" },
        { "mnt_count", "Current mount count" },
        { "max_mnt_count", "Maximum mount count" },
        { "check_interval", "fsck check interval" },
    };
    EditRequest req;
    EditResult result;
    UiBuffer ui;
    int choice;
    char input[128];
    char err[256];
    uint32_t u32;
    int16_t i16;

    if (!ctx->write_enabled || ctx->readonly_forced) {
        message_dialog("Edit Superblock", "Write mode is disabled. Restart with --write.");
        return;
    }

    choice = list_dialog("Edit Superblock", "Choose field to update", NULL, NULL,
                         fields, sizeof(fields) / sizeof(fields[0]), 0);
    if (choice < 0) {
        return;
    }

    if (input_dialog("Edit Superblock", "New value:", input, sizeof(input), "") != 0) {
        return;
    }

    memset(&req, 0, sizeof(req));
    req.target = EDIT_TARGET_SUPER;

    if (choice == 0) {
        size_t len = strlen(input);
        if (len > 16) {
            message_dialog("Edit Superblock", "Volume name must be <= 16 chars.");
            return;
        }
        req.as.super.set_volume_name = true;
        memset(req.as.super.volume_name, 0, sizeof(req.as.super.volume_name));
        memcpy(req.as.super.volume_name, input, len);
    } else if (choice == 1) {
        if (str_to_u32(input, &u32) != 0 || u32 > 0xffffU) {
            message_dialog("Edit Superblock", "Invalid mount count.");
            return;
        }
        req.as.super.set_mount_count = true;
        req.as.super.mount_count = (uint16_t)u32;
    } else if (choice == 2) {
        if (parse_i16(input, &i16) != 0) {
            message_dialog("Edit Superblock", "Invalid max mount count.");
            return;
        }
        req.as.super.set_max_mount_count = true;
        req.as.super.max_mount_count = i16;
    } else if (choice == 3) {
        if (str_to_u32(input, &u32) != 0) {
            message_dialog("Edit Superblock", "Invalid check interval.");
            return;
        }
        req.as.super.set_check_interval = true;
        req.as.super.check_interval = u32;
    }

    if (editor_apply(ctx, super, &req, &result, err, sizeof(err)) != 0) {
        message_dialog("Edit Superblock", err);
        return;
    }

    if (ext4_read_superblock(ctx, super->offset, super, err, sizeof(err)) != 0) {
        message_dialog("Edit Superblock", err);
        return;
    }

    ui_clear(&ui);
    ui_add_line(&ui, "%s", result.message);
    if (result.backup_created) {
        ui_add_line(&ui, "Backup: %s", result.backup_path);
    }
    output_dialog("Edit Superblock", &ui);
}

static void action_edit_inode(Ext4Context *ctx, Ext4SuperView *super) {
    const MenuItem fields[] = {
        { "mode", "UNIX mode (0..65535)" },
        { "uid", "User id" },
        { "gid", "Group id" },
        { "atime", "Access time (epoch)" },
        { "ctime", "Change time (epoch)" },
        { "mtime", "Modify time (epoch)" },
        { "flags", "Inode flags (u32)" },
    };
    EditRequest req;
    EditResult result;
    UiBuffer ui;
    int choice;
    char inode_input[64];
    char value_input[128];
    char err[256];
    uint32_t inode_no;
    uint32_t value;

    if (!ctx->write_enabled || ctx->readonly_forced) {
        message_dialog("Edit Inode", "Write mode is disabled. Restart with --write.");
        return;
    }

    if (input_dialog("Edit Inode", "Inode number:", inode_input, sizeof(inode_input), "2") != 0) {
        return;
    }

    if (str_to_u32(inode_input, &inode_no) != 0) {
        message_dialog("Edit Inode", "Invalid inode number.");
        return;
    }

    choice = list_dialog("Edit Inode", "Choose field to update", NULL, NULL,
                         fields, sizeof(fields) / sizeof(fields[0]), 0);
    if (choice < 0) {
        return;
    }

    if (input_dialog("Edit Inode", "New value:", value_input, sizeof(value_input), "") != 0) {
        return;
    }

    if (str_to_u32(value_input, &value) != 0) {
        message_dialog("Edit Inode", "Invalid numeric value.");
        return;
    }

    memset(&req, 0, sizeof(req));
    req.target = EDIT_TARGET_INODE;
    req.as.inode.inode_no = inode_no;

    if (choice == 0) {
        if (value > 0xffffU) {
            message_dialog("Edit Inode", "Mode must be <= 65535.");
            return;
        }
        req.as.inode.fields.set_mode = true;
        req.as.inode.fields.mode = (uint16_t)value;
    } else if (choice == 1) {
        req.as.inode.fields.set_uid = true;
        req.as.inode.fields.uid = value;
    } else if (choice == 2) {
        req.as.inode.fields.set_gid = true;
        req.as.inode.fields.gid = value;
    } else if (choice == 3) {
        req.as.inode.fields.set_atime = true;
        req.as.inode.fields.atime = value;
    } else if (choice == 4) {
        req.as.inode.fields.set_ctime = true;
        req.as.inode.fields.ctime = value;
    } else if (choice == 5) {
        req.as.inode.fields.set_mtime = true;
        req.as.inode.fields.mtime = value;
    } else if (choice == 6) {
        req.as.inode.fields.set_flags = true;
        req.as.inode.fields.flags = value;
    }

    if (editor_apply(ctx, super, &req, &result, err, sizeof(err)) != 0) {
        message_dialog("Edit Inode", err);
        return;
    }

    ui_clear(&ui);
    ui_add_line(&ui, "%s", result.message);
    if (result.backup_created) {
        ui_add_line(&ui, "Backup: %s", result.backup_path);
    }
    output_dialog("Edit Inode", &ui);
}

static void action_help(void) {
    UiBuffer ui;

    ui_clear(&ui);
    ui_add_line(&ui, "Navigation");
    ui_add_line(&ui, "  Up/Down - move in lists");
    ui_add_line(&ui, "  Enter   - select");
    ui_add_line(&ui, "  Esc     - back/cancel");
    ui_add_line(&ui, "  PgUp/PgDn - scroll result dialogs");
    ui_add_line(&ui, "");
    ui_add_line(&ui, "Main menu actions");
    ui_add_line(&ui, "  View Superblock          - show ext4 superblock fields");
    ui_add_line(&ui, "  Backup Superblocks       - scan and show backup superblocks");
    ui_add_line(&ui, "  View Group Descriptor    - inspect specific block group descriptor");
    ui_add_line(&ui, "  View Inode               - inspect inode metadata");
    ui_add_line(&ui, "  List Directory           - list entries for path or inode");
    ui_add_line(&ui, "  Find By Path/Name/Inode  - search utilities");
    ui_add_line(&ui, "  Edit Superblock/Inode    - safe metadata changes (write mode only)");
    ui_add_line(&ui, "");
    ui_add_line(&ui, "Each edit creates a backup image: <image>.<timestamp>.<nn>.bak");
    output_dialog("Help", &ui);
}

int tui_run(Ext4Context *ctx, Ext4SuperView *super) {
    const MenuItem main_items[] = {
        { "View Superblock", "Inspect primary superblock" },
        { "Backup Superblocks", "List candidate backup copies" },
        { "View Group Descriptor", "Inspect one group descriptor" },
        { "View Inode", "Inspect one inode" },
        { "List Directory", "List entries for path or inode" },
        { "Find By Path", "Resolve absolute path to inode" },
        { "Find By Inode", "Resolve inode to path" },
        { "Find By Name", "Search entry name in tree" },
        { "Edit Superblock", "Safe superblock metadata update" },
        { "Edit Inode", "Safe inode metadata update" },
        { "Help", "Show interface help" },
        { "Exit", "Quit ext4tool" },
    };
    int selected = 0;
    int choice;

    initscr();
    cbreak();
    noecho();
    curs_set(0);
    keypad(stdscr, TRUE);

    while (1) {
        choice = list_dialog("ext4tool", "Select operation", ctx, super,
                             main_items, sizeof(main_items) / sizeof(main_items[0]), selected);
        if (choice < 0 || choice == 11) {
            break;
        }

        selected = choice;

        if (choice == 0) {
            action_super(super);
        } else if (choice == 1) {
            action_backups(ctx, super);
        } else if (choice == 2) {
            action_group(ctx, super);
        } else if (choice == 3) {
            action_inode(ctx, super);
        } else if (choice == 4) {
            action_ls(ctx, super);
        } else if (choice == 5) {
            action_find_path(ctx, super);
        } else if (choice == 6) {
            action_find_inode(ctx, super);
        } else if (choice == 7) {
            action_find_name(ctx, super);
        } else if (choice == 8) {
            action_edit_super(ctx, super);
        } else if (choice == 9) {
            action_edit_inode(ctx, super);
        } else if (choice == 10) {
            action_help();
        }
    }

    endwin();
    return 0;
}
