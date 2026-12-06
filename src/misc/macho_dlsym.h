#ifndef MACHO_DLSYM_H
#define MACHO_DLSYM_H

static struct mach_header_64 *macho_find_image_header(const char *target_name, intptr_t *slide)
{
    uint32_t image_count = _dyld_image_count();

    for (uint32_t i = 0; i < image_count; ++i) {
        const char *image_name = _dyld_get_image_name(i);
        if (!image_name) continue;

        if (string_equals(image_name, target_name)) {
            *slide = _dyld_get_image_vmaddr_slide(i);
            return (struct mach_header_64 *)_dyld_get_image_header(i);
        }
    }

    return NULL;
}

static void *macho_find_symbol(const char *target_image, const char *target_symbol)
{
    intptr_t slide = 0;
    struct mach_header_64 *header = macho_find_image_header(target_image, &slide);
    if (!header) return NULL;

    struct segment_command_64 *linkedit_segment = NULL;
    struct symtab_command *symtab_command = NULL;

    uint64_t offset = sizeof(struct mach_header_64);
    uint64_t end = sizeof(struct mach_header_64) + header->sizeofcmds;

    for (uint32_t i = 0; i < header->ncmds && offset + sizeof(struct load_command) <= end; ++i) {
        struct load_command *cmd = (struct load_command *)((uint8_t *)header + offset);
        if (cmd->cmdsize < sizeof(struct load_command) || offset + cmd->cmdsize > end) break;

        if (cmd->cmd == LC_SEGMENT_64 && cmd->cmdsize >= sizeof(struct segment_command_64)) {
            struct segment_command_64 *segment = (struct segment_command_64 *)cmd;
            if (strncmp(segment->segname, SEG_LINKEDIT, sizeof(segment->segname)) == 0) {
                linkedit_segment = segment;
            }
        } else if (cmd->cmd == LC_SYMTAB && cmd->cmdsize >= sizeof(struct symtab_command)) {
            symtab_command = (struct symtab_command *)cmd;
        }

        if (linkedit_segment && symtab_command) break;
        offset += cmd->cmdsize;
    }

    if (!linkedit_segment || !symtab_command) return NULL;

    uintptr_t linkedit_base = (uintptr_t)(linkedit_segment->vmaddr - linkedit_segment->fileoff) + (uintptr_t)slide;
    const char *symbol_str = (const char *)(linkedit_base + symtab_command->stroff);
    const struct nlist_64 *symbol_sym = (const struct nlist_64 *)(linkedit_base + symtab_command->symoff);

    for (uint32_t i = 0; i < symtab_command->nsyms; ++i) {
        const struct nlist_64 *entry = &symbol_sym[i];
        if (entry->n_type & N_STAB) continue;
        if ((entry->n_type & N_TYPE) == N_UNDF) continue;
        if (entry->n_un.n_strx >= symtab_command->strsize) continue;

        const char *symbol_name = symbol_str + entry->n_un.n_strx;
        if (string_equals(symbol_name, target_symbol)) {
            return (void *)((uintptr_t)entry->n_value + (uintptr_t)slide);
        }
    }

    return NULL;
}

#endif
