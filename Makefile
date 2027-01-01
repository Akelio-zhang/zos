.DEFAULT_GOAL := all

CC = gcc
LD = ld
NASM ?= nasm
QEMU ?= qemu-system-i386
BUILD := build
KERNEL := $(BUILD)/hx_kernel
USER_PROGRAMS := echo counter fault
USER_ELFS := $(addprefix $(BUILD)/user/,$(addsuffix .elf,$(USER_PROGRAMS)))

C_SOURCES := $(sort $(shell find drivers init kernel libs -name '*.c'))
S_SOURCES := boot/boot.s $(sort $(shell find kernel -name '*.s'))
C_OBJECTS := $(C_SOURCES:%.c=$(BUILD)/%.o)
S_OBJECTS := $(S_SOURCES:%.s=$(BUILD)/%.o)
OBJECTS := $(S_OBJECTS) $(C_OBJECTS)
ifeq ($(TRACE),1)
OBJECTS += $(BUILD)/tests/elf_trace.o
override CPPFLAGS += -DZOS_TEST_TRACE -I$(BUILD)
MUTANT := $(BUILD)/tests/second_fit.o
WRAP := pmm_alloc
else ifeq ($(TRACE),wait)
OBJECTS += $(BUILD)/tests/wait_trace.o
override CPPFLAGS += -DZOS_TEST_WAIT -Itests
else ifeq ($(TRACE),schedule)
OBJECTS += $(BUILD)/tests/kernel_trace.o
override CPPFLAGS += -DZOS_TEST_SCHEDULE -I$(BUILD)
MUTANT := $(BUILD)/tests/wrong_status.o
WRAP := process_reap
endif

KERNEL_CFLAGS := -std=gnu89 -m32 -march=i386 -Wall -ffreestanding -g \
                 -fno-pie -fno-stack-protector -fno-omit-frame-pointer \
                 -fno-asynchronous-unwind-tables -Iinclude
QEMU_FLAGS := -kernel $(KERNEL)

.PHONY: all clean qemu qemu-nox debug
all: $(KERNEL)

$(KERNEL): $(OBJECTS) scripts/kernel.ld Makefile
	$(LD) -T scripts/kernel.ld -m elf_i386 -nostdlib $(OBJECTS) -o $@

ifneq ($(MUTANT),)
$(BUILD)/hx_mutant: $(OBJECTS) $(MUTANT) scripts/kernel.ld Makefile
	$(LD) -T scripts/kernel.ld -m elf_i386 -nostdlib --wrap=$(WRAP) $(filter %.o,$^) -o $@
-include $(MUTANT:.o=.d)
endif

$(BUILD)/%.o: %.c Makefile
	@mkdir -p $(@D)
	$(CC) $(KERNEL_CFLAGS) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/%.o: %.s Makefile
	@mkdir -p $(@D)
	$(NASM) -f elf32 -g -F dwarf $< -o $@

$(BUILD)/kernel/user/images.o: kernel/user/images.s $(USER_ELFS) Makefile
	@mkdir -p $(@D)
	$(NASM) -f elf32 -g -F dwarf -DUSER_DIR='"$(BUILD)/user/"' $< -o $@

$(USER_ELFS): $(BUILD)/user/%.elf: $(BUILD)/user/start.o $(BUILD)/user/%.o user/user.ld Makefile
	$(LD) -T user/user.ld -m elf_i386 -nostdlib $(filter %.o,$^) -o $@

-include $(C_OBJECTS:.o=.d) $(USER_ELFS:.elf=.d)

qemu: $(KERNEL)
	$(QEMU) $(QEMU_FLAGS)

qemu-nox: $(KERNEL)
	$(QEMU) $(QEMU_FLAGS) -display curses

debug: $(KERNEL)
	$(QEMU) $(QEMU_FLAGS) -S -gdb tcp:127.0.0.1:1234

clean:
	$(RM) -r $(BUILD)

.PHONY: check check-pressure check-tla check-tla-p1 check-trace check-contracts verify
verify: check-contracts check-tla check check-trace

check-contracts:
	python3 scripts/check_contracts.py "$(CONTRACT_BASE)"

.PHONY: check-elf-trace check-schedule
check-trace: check-elf-trace check-schedule check-wait

.PHONY: check-wait
check-wait:
	$(MAKE) TRACE=wait BUILD=$(BUILD)/wait all
	python3 scripts/check_wait.py "$(BUILD)" "$(QEMU)"

check-schedule:
	python3 scripts/check_trace.py generate-kernel "$(BUILD)"
	$(MAKE) TRACE=schedule BUILD=$(BUILD)/schedule all $(BUILD)/schedule/hx_mutant
	python3 scripts/check_trace.py validate-kernel "$(BUILD)" "$(QEMU)"

check-elf-trace:
	python3 scripts/check_trace.py generate "$(BUILD)"
	$(MAKE) TRACE=1 BUILD=$(BUILD)/trace all $(BUILD)/trace/hx_mutant
	python3 scripts/check_trace.py validate "$(BUILD)" "$(QEMU)"

check-tla:
	sh scripts/check_tla.sh "$(BUILD)/tla"

check-tla-p1:
	sh scripts/check_tla.sh "$(BUILD)/tla" Memory Timer

check-pressure:
	$(MAKE) BUILD=$(BUILD)/pressure CPPFLAGS="$(CPPFLAGS) -DZOS_TEST_PRESSURE" all
	python3 scripts/check_boot.py "$(QEMU)" "$(BUILD)/pressure/hx_kernel" pressure

check: $(KERNEL) check-pressure
	$(MAKE) BUILD=$(BUILD)/exceptions CPPFLAGS="$(CPPFLAGS) -DZOS_TEST_EXCEPTIONS" all
	python3 scripts/check_boot.py "$(QEMU)" "$(KERNEL)" normal
	python3 scripts/check_boot.py "$(QEMU)" "$(BUILD)/exceptions/hx_kernel" exceptions
