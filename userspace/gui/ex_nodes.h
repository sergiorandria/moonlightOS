/*
 * ex_nodes.h - node kinds and the fixed namespace table.
 *
 * Verbatim split from explorer.h; included only by that header. Not
 * standalone: shares the node model and geometry defined in earlier
 * unity headers.
 */
#ifndef EX_NODES_H
#define EX_NODES_H

/* ---- node kinds -------------------------------------------------------- */
#define EX_KIND_ROOT 0
#define EX_KIND_FOLDER 1
#define EX_KIND_FILE 2

#define EX_NODES 12
#define EX_NONE 0xFFu

typedef struct
{
    const char *name;
    uint8_t kind;
    uint8_t parent; /* EX_NONE at the root */
} ex_node_t;

/* Table order is display order inside a folder, and a node id is its index,
 * so the same entry always appears in the same row. The root is "/" and the
 * six directories under it are the ones this image actually uses: binaries,
 * configuration, homes, devices, scratch space and the read-only tree. A
 * drive letter (C:) would describe a namespace this machine does not have. */
static const ex_node_t ex_nodes[EX_NODES] = {
    {"/", EX_KIND_ROOT, EX_NONE},
    {"bin", EX_KIND_FOLDER, 0u},
    {"etc", EX_KIND_FOLDER, 0u},
    {"home", EX_KIND_FOLDER, 0u},
    {"dev", EX_KIND_FOLDER, 0u},
    {"tmp", EX_KIND_FOLDER, 0u},
    {"usr", EX_KIND_FOLDER, 0u},
    {"moonsh", EX_KIND_FILE, 1u},
    {"ls", EX_KIND_FILE, 1u},
    {"passwd", EX_KIND_FILE, 2u},
    {"motd", EX_KIND_FILE, 2u},
    {"null", EX_KIND_FILE, 4u},
};

#endif /* EX_NODES_H */
