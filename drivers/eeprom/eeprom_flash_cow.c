// Copyright 2026
// SPDX-License-Identifier: GPL-2.0-or-later

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "eeprom.h"
#include "eeprom_driver.h"
#include "eeprom_flash_cow.h"
#include "eeprom_flash_cow_internal.h"
#include "timer.h"

enum {
    EEPROM_FLASH_COW_PHYSICAL_PAGE_COUNT = EEPROM_FLASH_COW_BACKING_SIZE / EEPROM_FLASH_COW_BACKING_PAGE_SIZE,
    EEPROM_FLASH_COW_PAGE_DATA_SIZE      = EEPROM_FLASH_COW_BACKING_PAGE_SIZE - EEPROM_FLASH_COW_PAGE_HEADER_SIZE,
};

static const uint8_t  eeprom_flash_cow_invalid_page     = 0xFF;
static const uint32_t eeprom_flash_cow_commit           = 0x4550524D;
static const uint32_t eeprom_flash_cow_fnv_offset_basis = 0x811C9DC5;
static const uint32_t eeprom_flash_cow_fnv_prime        = 0x01000193;

typedef struct {
    uint32_t sequence;
    uint16_t logical_page;
    uint16_t reserved;
    uint32_t checksum;
    uint32_t commit;
} eeprom_flash_cow_page_header_t;

typedef struct {
    uint8_t  data[EEPROM_FLASH_COW_PAGE_DATA_SIZE];
    uint8_t  logical_page;
    bool     valid;
    bool     dirty;
    uint32_t dirty_at;
    uint32_t generation;
} eeprom_flash_cow_cache_t;

typedef enum {
    EEPROM_FLASH_COW_WRITE_IDLE,
    EEPROM_FLASH_COW_WRITE_RETRY,
    EEPROM_FLASH_COW_WRITE_ERASE,
    EEPROM_FLASH_COW_WRITE_HEADER,
    EEPROM_FLASH_COW_WRITE_DATA,
    EEPROM_FLASH_COW_WRITE_COMMIT,
    EEPROM_FLASH_COW_WRITE_VERIFY,
} eeprom_flash_cow_write_state_t;

typedef struct {
    eeprom_flash_cow_page_header_t header;
    uint8_t                        data[EEPROM_FLASH_COW_PAGE_DATA_SIZE];
    uint32_t                       generation;
    uint32_t                       retry_at;
    uint16_t                       offset;
    uint8_t                        physical_page;
    uint8_t                        state;
} eeprom_flash_cow_write_t;

static struct {
    uint8_t                  physical_page[EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT];
    uint32_t                 latest_sequence;
    uint8_t                  next_physical_page;
    eeprom_flash_cow_cache_t cache;
    eeprom_flash_cow_write_t write;
} eeprom_flash_cow;

_Static_assert(EEPROM_FLASH_COW_BACKING_SIZE % EEPROM_FLASH_COW_BACKING_PAGE_SIZE == 0U, "EEPROM Flash CoW backing must contain complete pages");
_Static_assert(EEPROM_FLASH_COW_PHYSICAL_PAGE_COUNT <= UINT8_MAX, "EEPROM Flash CoW has too many physical pages");
_Static_assert(EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT <= UINT8_MAX, "EEPROM Flash CoW has too many logical pages");
_Static_assert(EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT * 2U == EEPROM_FLASH_COW_PHYSICAL_PAGE_COUNT, "EEPROM Flash CoW requires one spare page per logical page");
_Static_assert(sizeof(eeprom_flash_cow_page_header_t) == EEPROM_FLASH_COW_PAGE_HEADER_SIZE, "EEPROM page header size mismatch");
_Static_assert(offsetof(eeprom_flash_cow_page_header_t, commit) == 12U, "EEPROM commit word must be programmed last");
_Static_assert(EEPROM_FLASH_COW_BACKING_WRITE_SIZE == sizeof(uint32_t), "EEPROM Flash CoW currently requires 32-bit backing writes");
_Static_assert(EEPROM_FLASH_COW_PAGE_HEADER_SIZE % EEPROM_FLASH_COW_BACKING_WRITE_SIZE == 0U, "EEPROM page header must contain complete backing writes");
_Static_assert(EEPROM_FLASH_COW_PAGE_DATA_SIZE % EEPROM_FLASH_COW_BACKING_WRITE_SIZE == 0U, "EEPROM page data must contain complete backing writes");
_Static_assert(EEPROM_FLASH_COW_BACKING_PAGE_SIZE <= UINT16_MAX, "EEPROM page size does not fit the write state");
_Static_assert(EEPROM_SIZE == EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT * EEPROM_FLASH_COW_PAGE_DATA_SIZE, "EEPROM size mismatch");
_Static_assert(EEPROM_FLASH_COW_WRITE_VERIFY <= UINT8_MAX, "EEPROM write state does not fit");

static inline uint32_t eeprom_flash_cow_page_offset(uint8_t physical_page) {
    return (uint32_t)physical_page * EEPROM_FLASH_COW_BACKING_PAGE_SIZE;
}

static uint32_t eeprom_flash_cow_fnv_update(uint32_t hash, const uint8_t *data, size_t length) {
    while (length-- > 0U) {
        hash ^= *data++;
        hash *= eeprom_flash_cow_fnv_prime;
    }
    return hash;
}

static uint32_t eeprom_flash_cow_checksum(uint32_t sequence, uint16_t logical_page, const uint8_t *data) {
    uint32_t hash = eeprom_flash_cow_fnv_offset_basis;

    hash = eeprom_flash_cow_fnv_update(hash, (const uint8_t *)&sequence, sizeof(sequence));
    hash = eeprom_flash_cow_fnv_update(hash, (const uint8_t *)&logical_page, sizeof(logical_page));
    return eeprom_flash_cow_fnv_update(hash, data, EEPROM_FLASH_COW_PAGE_DATA_SIZE);
}

static bool eeprom_flash_cow_backing_checksum(const eeprom_flash_cow_page_header_t *header, uint8_t physical_page, uint32_t *checksum) {
    uint8_t  buffer[32];
    uint32_t hash   = eeprom_flash_cow_fnv_offset_basis;
    uint32_t offset = eeprom_flash_cow_page_offset(physical_page) + EEPROM_FLASH_COW_PAGE_HEADER_SIZE;
    size_t   length = EEPROM_FLASH_COW_PAGE_DATA_SIZE;

    hash = eeprom_flash_cow_fnv_update(hash, (const uint8_t *)&header->sequence, sizeof(header->sequence));
    hash = eeprom_flash_cow_fnv_update(hash, (const uint8_t *)&header->logical_page, sizeof(header->logical_page));

    while (length > 0U) {
        const size_t chunk = length < sizeof(buffer) ? length : sizeof(buffer);

        if (!eeprom_flash_cow_backing_read(offset, buffer, chunk)) {
            return false;
        }
        hash = eeprom_flash_cow_fnv_update(hash, buffer, chunk);
        offset += chunk;
        length -= chunk;
    }

    *checksum = hash;
    return true;
}

static bool eeprom_flash_cow_copy_from_backing(uint8_t *destination, uint32_t offset, size_t length) {
    return eeprom_flash_cow_backing_read(offset, destination, length);
}

static bool eeprom_flash_cow_read_header(uint8_t physical_page, eeprom_flash_cow_page_header_t *header) {
    return eeprom_flash_cow_copy_from_backing((uint8_t *)header, eeprom_flash_cow_page_offset(physical_page), sizeof(*header));
}

static bool eeprom_flash_cow_sequence_is_newer(uint32_t candidate, uint32_t reference) {
    return (int32_t)(candidate - reference) > 0;
}

static bool eeprom_flash_cow_page_is_valid(uint8_t physical_page, eeprom_flash_cow_page_header_t *header) {
    uint32_t checksum;

    return eeprom_flash_cow_read_header(physical_page, header) && header->commit == eeprom_flash_cow_commit && header->sequence != 0U && header->logical_page < EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT && eeprom_flash_cow_backing_checksum(header, physical_page, &checksum) && header->checksum == checksum;
}

static void eeprom_flash_cow_reset_state(void) {
    memset(eeprom_flash_cow.physical_page, eeprom_flash_cow_invalid_page, sizeof(eeprom_flash_cow.physical_page));
    memset(&eeprom_flash_cow.cache, 0, sizeof(eeprom_flash_cow.cache));
    memset(&eeprom_flash_cow.write, 0, sizeof(eeprom_flash_cow.write));
    eeprom_flash_cow.latest_sequence    = 0U;
    eeprom_flash_cow.next_physical_page = 0U;
}

static void eeprom_flash_cow_scan_pages(void) {
    for (uint8_t physical_page = 0; physical_page < EEPROM_FLASH_COW_PHYSICAL_PAGE_COUNT; ++physical_page) {
        eeprom_flash_cow_page_header_t header;

        if (!eeprom_flash_cow_page_is_valid(physical_page, &header)) {
            continue;
        }

        const uint8_t logical_page = header.logical_page;
        const uint8_t mapped_page  = eeprom_flash_cow.physical_page[logical_page];
        if (mapped_page == eeprom_flash_cow_invalid_page) {
            eeprom_flash_cow.physical_page[logical_page] = physical_page;
        } else {
            eeprom_flash_cow_page_header_t mapped_header;

            if (!eeprom_flash_cow_read_header(mapped_page, &mapped_header) || eeprom_flash_cow_sequence_is_newer(header.sequence, mapped_header.sequence)) {
                eeprom_flash_cow.physical_page[logical_page] = physical_page;
            }
        }
        if (eeprom_flash_cow.latest_sequence == 0U || eeprom_flash_cow_sequence_is_newer(header.sequence, eeprom_flash_cow.latest_sequence)) {
            eeprom_flash_cow.latest_sequence = header.sequence;
        }
    }
}

static inline bool eeprom_flash_cow_page_is_mapped(uint8_t physical_page) {
    for (uint8_t logical_page = 0; logical_page < EEPROM_FLASH_COW_LOGICAL_PAGE_COUNT; ++logical_page) {
        if (eeprom_flash_cow.physical_page[logical_page] == physical_page) {
            return true;
        }
    }
    return false;
}

static uint8_t eeprom_flash_cow_find_page(bool require_erased) {
    for (uint8_t count = 0U; count < EEPROM_FLASH_COW_PHYSICAL_PAGE_COUNT; ++count) {
        const uint8_t physical_page         = eeprom_flash_cow.next_physical_page;
        eeprom_flash_cow.next_physical_page = (physical_page + 1U) % EEPROM_FLASH_COW_PHYSICAL_PAGE_COUNT;

        if (eeprom_flash_cow_page_is_mapped(physical_page)) {
            continue;
        }
        if (!require_erased || eeprom_flash_cow_backing_page_is_erased(physical_page)) {
            return physical_page;
        }
    }
    return eeprom_flash_cow_invalid_page;
}

static void eeprom_flash_cow_capture_write(void) {
    eeprom_flash_cow_write_t *write    = &eeprom_flash_cow.write;
    uint32_t                  sequence = eeprom_flash_cow.latest_sequence + 1U;

    if (sequence == 0U) {
        sequence = 1U;
    }

    /* Keep a stable page image while callers can continue updating the cache. */
    memcpy(write->data, eeprom_flash_cow.cache.data, sizeof(write->data));
    write->header = (eeprom_flash_cow_page_header_t){
        .sequence     = sequence,
        .logical_page = eeprom_flash_cow.cache.logical_page,
        .reserved     = 0U,
        .checksum     = eeprom_flash_cow_checksum(sequence, eeprom_flash_cow.cache.logical_page, write->data),
        .commit       = eeprom_flash_cow_commit,
    };
    write->generation = eeprom_flash_cow.cache.generation;
}

static bool eeprom_flash_cow_start_write(void) {
    uint8_t physical_page = eeprom_flash_cow_find_page(true);

    if (physical_page != eeprom_flash_cow_invalid_page) {
        eeprom_flash_cow.write.physical_page = physical_page;
        eeprom_flash_cow.write.offset        = 0U;
        eeprom_flash_cow.write.state         = EEPROM_FLASH_COW_WRITE_HEADER;
        return true;
    }

    physical_page = eeprom_flash_cow_find_page(false);
    if (physical_page == eeprom_flash_cow_invalid_page) {
        return false;
    }

    if (eeprom_flash_cow_backing_start_erase(physical_page) == EEPROM_FLASH_COW_BACKING_ERROR) {
        return false;
    }

    eeprom_flash_cow.write.physical_page = physical_page;
    eeprom_flash_cow.write.offset        = 0U;
    eeprom_flash_cow.write.state         = EEPROM_FLASH_COW_WRITE_ERASE;
    return true;
}

static bool eeprom_flash_cow_begin_write(void) {
    eeprom_flash_cow_capture_write();

    if (eeprom_flash_cow_start_write()) {
        return true;
    }

    eeprom_flash_cow.write.state = EEPROM_FLASH_COW_WRITE_IDLE;
    return false;
}

static void eeprom_flash_cow_write_failed(void) {
    eeprom_flash_cow.write.state    = EEPROM_FLASH_COW_WRITE_RETRY;
    eeprom_flash_cow.write.retry_at = timer_read32();
}

static inline bool eeprom_flash_cow_write_has_page(uint8_t logical_page) {
    return eeprom_flash_cow.write.state != EEPROM_FLASH_COW_WRITE_IDLE && eeprom_flash_cow.write.header.logical_page == logical_page;
}

static bool eeprom_flash_cow_program_next_write(uint32_t page_offset, const uint8_t *data) {
    eeprom_flash_cow_write_t *write = &eeprom_flash_cow.write;

    /* One backing write keeps each program operation short for scan and PWM. */
    if (!eeprom_flash_cow_backing_program(page_offset + write->offset, data + write->offset, EEPROM_FLASH_COW_BACKING_WRITE_SIZE)) {
        eeprom_flash_cow_write_failed();
        return false;
    }

    write->offset += EEPROM_FLASH_COW_BACKING_WRITE_SIZE;
    return true;
}

static bool eeprom_flash_cow_write_task(void) {
    eeprom_flash_cow_write_t *write       = &eeprom_flash_cow.write;
    const uint32_t            page_offset = eeprom_flash_cow_page_offset(write->physical_page);

    switch (write->state) {
        case EEPROM_FLASH_COW_WRITE_IDLE:
            if (!eeprom_flash_cow.cache.dirty || eeprom_flash_cow_begin_write()) {
                return true;
            }
            eeprom_flash_cow_write_failed();
            return false;

        case EEPROM_FLASH_COW_WRITE_RETRY:
            if (timer_elapsed32(write->retry_at) < EEPROM_FLASH_COW_FLUSH_MS) {
                return true;
            }
            if (eeprom_flash_cow_start_write()) {
                return true;
            }
            eeprom_flash_cow_write_failed();
            return false;

        case EEPROM_FLASH_COW_WRITE_ERASE: {
            const eeprom_flash_cow_backing_status_t status = eeprom_flash_cow_backing_query_erase();

            if (status == EEPROM_FLASH_COW_BACKING_BUSY) {
                return true;
            }
            if (status != EEPROM_FLASH_COW_BACKING_READY) {
                eeprom_flash_cow_write_failed();
                return false;
            }
            write->offset = 0U;
            write->state  = EEPROM_FLASH_COW_WRITE_HEADER;
            return true;
        }

        case EEPROM_FLASH_COW_WRITE_HEADER:
            if (!eeprom_flash_cow_program_next_write(page_offset, (const uint8_t *)&write->header)) {
                return false;
            }
            if (write->offset == offsetof(eeprom_flash_cow_page_header_t, commit)) {
                write->offset = 0U;
                write->state  = EEPROM_FLASH_COW_WRITE_DATA;
            }
            return true;

        case EEPROM_FLASH_COW_WRITE_DATA:
            if (!eeprom_flash_cow_program_next_write(page_offset + EEPROM_FLASH_COW_PAGE_HEADER_SIZE, write->data)) {
                return false;
            }
            if (write->offset == sizeof(write->data)) {
                write->offset = 0U;
                write->state  = EEPROM_FLASH_COW_WRITE_COMMIT;
            }
            return true;

        case EEPROM_FLASH_COW_WRITE_COMMIT:
            if (!eeprom_flash_cow_program_next_write(page_offset + offsetof(eeprom_flash_cow_page_header_t, commit), (const uint8_t *)&write->header.commit)) {
                return false;
            }
            write->state = EEPROM_FLASH_COW_WRITE_VERIFY;
            return true;

        case EEPROM_FLASH_COW_WRITE_VERIFY: {
            eeprom_flash_cow_page_header_t header;

            if (!eeprom_flash_cow_page_is_valid(write->physical_page, &header)) {
                eeprom_flash_cow_write_failed();
                return false;
            }

            const uint8_t logical_page                   = write->header.logical_page;
            eeprom_flash_cow.physical_page[logical_page] = write->physical_page;
            eeprom_flash_cow.latest_sequence             = write->header.sequence;
            if (eeprom_flash_cow.cache.logical_page == logical_page && eeprom_flash_cow.cache.generation == write->generation) {
                eeprom_flash_cow.cache.dirty = false;
            }
            write->state = EEPROM_FLASH_COW_WRITE_IDLE;
            return true;
        }
    }

    eeprom_flash_cow_write_failed();
    return false;
}

static bool eeprom_flash_cow_flush_cache(void) {
    while (eeprom_flash_cow.cache.dirty || eeprom_flash_cow.write.state != EEPROM_FLASH_COW_WRITE_IDLE) {
        if (eeprom_flash_cow.write.state == EEPROM_FLASH_COW_WRITE_ERASE) {
            if (!eeprom_flash_cow_backing_wait_erase()) {
                eeprom_flash_cow_write_failed();
                return false;
            }
            eeprom_flash_cow.write.offset = 0U;
            eeprom_flash_cow.write.state  = EEPROM_FLASH_COW_WRITE_HEADER;
        } else if (eeprom_flash_cow.write.state == EEPROM_FLASH_COW_WRITE_RETRY) {
            if (!eeprom_flash_cow_start_write()) {
                return false;
            }
        } else if (!eeprom_flash_cow_write_task()) {
            return false;
        }
    }

    return true;
}

static bool eeprom_flash_cow_load_cache(uint8_t logical_page) {
    if (eeprom_flash_cow.cache.valid && eeprom_flash_cow.cache.logical_page == logical_page) {
        return true;
    }
    if (eeprom_flash_cow.cache.valid && eeprom_flash_cow.cache.dirty) {
        if (eeprom_flash_cow.write.state == EEPROM_FLASH_COW_WRITE_IDLE) {
            /* The write snapshot owns the old page while this cache is reused. */
            if (!eeprom_flash_cow_begin_write()) {
                return false;
            }
        } else if (!eeprom_flash_cow_flush_cache()) {
            return false;
        }
    }

    eeprom_flash_cow.cache.logical_page = logical_page;
    eeprom_flash_cow.cache.valid        = true;
    eeprom_flash_cow.cache.dirty        = false;
    eeprom_flash_cow.cache.generation   = 0U;

    if (eeprom_flash_cow_write_has_page(logical_page)) {
        /* A pending snapshot is newer than the previous Flash record. */
        memcpy(eeprom_flash_cow.cache.data, eeprom_flash_cow.write.data, sizeof(eeprom_flash_cow.cache.data));
        eeprom_flash_cow.cache.generation = eeprom_flash_cow.write.generation;
    } else {
        const uint8_t physical_page = eeprom_flash_cow.physical_page[logical_page];

        if (physical_page == eeprom_flash_cow_invalid_page) {
            memset(eeprom_flash_cow.cache.data, 0, sizeof(eeprom_flash_cow.cache.data));
        } else {
            if (!eeprom_flash_cow_copy_from_backing(eeprom_flash_cow.cache.data, eeprom_flash_cow_page_offset(physical_page) + EEPROM_FLASH_COW_PAGE_HEADER_SIZE, sizeof(eeprom_flash_cow.cache.data))) {
                eeprom_flash_cow.cache.valid = false;
                return false;
            }
        }
    }
    return true;
}

static size_t eeprom_flash_cow_limit_length(uintptr_t offset, size_t length) {
    if (offset >= EEPROM_SIZE) {
        return 0U;
    }
    if (length > EEPROM_SIZE - offset) {
        return EEPROM_SIZE - offset;
    }
    return length;
}

void eeprom_driver_init(void) {
    if (!eeprom_flash_cow_backing_init()) {
        eeprom_flash_cow_backing_fatal("EEPROM Flash CoW backing init failed");
    }

    eeprom_flash_cow_reset_state();
    eeprom_flash_cow_scan_pages();
}

void eeprom_driver_format(bool erase) {
    if (erase) {
        eeprom_driver_erase();
    }
}

void eeprom_driver_erase(void) {
    for (uint8_t physical_page = 0; physical_page < EEPROM_FLASH_COW_PHYSICAL_PAGE_COUNT; ++physical_page) {
        if (eeprom_flash_cow_backing_start_erase(physical_page) == EEPROM_FLASH_COW_BACKING_ERROR || !eeprom_flash_cow_backing_wait_erase()) {
            eeprom_flash_cow_backing_fatal("EEPROM Flash CoW erase failed");
        }
    }
    eeprom_flash_cow_reset_state();
}

void eeprom_read_block(void *buffer, const void *address, size_t length) {
    uint8_t     *destination      = buffer;
    uintptr_t    offset           = (uintptr_t)address;
    const size_t requested_length = length;

    const size_t readable_length = eeprom_flash_cow_limit_length(offset, length);

    length = readable_length;

    while (length > 0U) {
        const uint8_t  logical_page = offset / EEPROM_FLASH_COW_PAGE_DATA_SIZE;
        const uint16_t page_offset  = offset % EEPROM_FLASH_COW_PAGE_DATA_SIZE;
        size_t         chunk        = EEPROM_FLASH_COW_PAGE_DATA_SIZE - page_offset;

        if (chunk > length) {
            chunk = length;
        }
        if (eeprom_flash_cow.cache.valid && eeprom_flash_cow.cache.logical_page == logical_page) {
            memcpy(destination, eeprom_flash_cow.cache.data + page_offset, chunk);
        } else if (eeprom_flash_cow_write_has_page(logical_page)) {
            memcpy(destination, eeprom_flash_cow.write.data + page_offset, chunk);
        } else {
            const uint8_t physical_page = eeprom_flash_cow.physical_page[logical_page];
            if (physical_page != eeprom_flash_cow_invalid_page) {
                if (!eeprom_flash_cow_copy_from_backing(destination, eeprom_flash_cow_page_offset(physical_page) + EEPROM_FLASH_COW_PAGE_HEADER_SIZE + page_offset, chunk)) {
                    memset(destination, 0, chunk);
                }
            } else {
                memset(destination, 0, chunk);
            }
        }

        destination += chunk;
        offset += chunk;
        length -= chunk;
    }

    if (readable_length < requested_length) {
        memset(destination, 0, requested_length - readable_length);
    }
}

void eeprom_write_block(const void *buffer, void *address, size_t length) {
    const uint8_t *source = buffer;
    uintptr_t      offset = (uintptr_t)address;

    length = eeprom_flash_cow_limit_length(offset, length);

    while (length > 0U) {
        const uint8_t  logical_page = offset / EEPROM_FLASH_COW_PAGE_DATA_SIZE;
        const uint16_t page_offset  = offset % EEPROM_FLASH_COW_PAGE_DATA_SIZE;
        size_t         chunk        = EEPROM_FLASH_COW_PAGE_DATA_SIZE - page_offset;

        if (chunk > length) {
            chunk = length;
        }
        if (!eeprom_flash_cow_load_cache(logical_page)) {
            return;
        }
        if (memcmp(eeprom_flash_cow.cache.data + page_offset, source, chunk) != 0) {
            memcpy(eeprom_flash_cow.cache.data + page_offset, source, chunk);
            eeprom_flash_cow.cache.dirty    = true;
            eeprom_flash_cow.cache.dirty_at = timer_read32();
            ++eeprom_flash_cow.cache.generation;
        }

        source += chunk;
        offset += chunk;
        length -= chunk;
    }
}

void eeprom_driver_task(void) {
    if (eeprom_flash_cow.write.state != EEPROM_FLASH_COW_WRITE_IDLE || (eeprom_flash_cow.cache.dirty && timer_elapsed32(eeprom_flash_cow.cache.dirty_at) >= EEPROM_FLASH_COW_FLUSH_MS)) {
        (void)eeprom_flash_cow_write_task();
    }
}

void eeprom_driver_flush(void) {
    (void)eeprom_flash_cow_flush_cache();
}
