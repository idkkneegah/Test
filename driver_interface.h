#pragma once
#include <Windows.h>
#include <iostream>
#include <stdint.h>

// ============================================================
// Shared memory structures - MUST match SealiumDriver kernel side
// ============================================================

enum e_operation : uint32_t
{
    op_ping          = 0,
    op_memory        = 1,
    op_batch_memory  = 2,
    op_complete      = 3,
    op_unload        = 4,
    op_ready         = 5,
    op_base          = 6
};

struct mm_copy_vm_params
{
    uint32_t source_pid;
    uint64_t source_address;
    uint32_t target_pid;
    uint64_t target_address;
    uint64_t base_address;
    size_t   size;
};

struct batch_memory_item
{
    uint32_t source_pid;
    uint64_t source_address;
    uint32_t target_pid;
    uint64_t target_address;
    size_t   size;
    LONG     result;   // NTSTATUS
};

struct batch_memory_params
{
    uint32_t count;
    uint64_t items_array_address;
};

struct mapped_memory
{
    uint32_t operation;
    union
    {
        mm_copy_vm_params   memory_operation_params;
        batch_memory_params batch_memory_params;
    };
};