#include "../../vm_manager/manager.h"
#include "../../memory_manager/memory.h"
#include <linux/kvm.h>
#include <stdio.h>
#include <stdlib.h>
#include <err.h>
#include <sys/ioctl.h>

extern int vcpufd;
extern struct kvm_run *run;

#define VM_MEMORY_SIZE  0xF000
#define STACK_ADDRESS   0xE000
#define STACK_SIZE      0x3000

#define MSR_EFER   0xC0000080
#define MSR_STAR   0xC0000081
#define MSR_LSTAR  0xC0000082
#define MSR_FMASK  0xC0000084

struct cpu_state {
    struct kvm_regs regs;
    struct kvm_sregs sregs;
    struct kvm_msr_entry msr[4];
};

int main(void)
{
    printf("RESTORE OPERATION\n");

    /* 1) VM vide */
    create_vm();
    create_bootstrap();
    add_memory(VM_MEMORY_SIZE, 0);
    create_stack(STACK_ADDRESS, STACK_SIZE);

    /* 2) Restaurer RAM */
    FILE *fmem = fopen("vm_mem.img", "rb");
    if (!fmem) err(1, "open vm_mem.img");
    fread(get_memory(), VM_MEMORY_SIZE, 1, fmem);
    fclose(fmem);

    /* 3) Restaurer CPU (regs + sregs + msr) */
    struct cpu_state st;
    FILE *fcpu = fopen("vm_state.img", "rb");
    if (!fcpu) err(1, "open vm_state.img");
    fread(&st, sizeof(st), 1, fcpu);
    fclose(fcpu);

    /* Eviter que RESTORE redéclenche SAVE si RAX=999 */
    if (st.regs.rax == 999) st.regs.rax = 0;

    /* ORDRE IMPORTANT */
    if (ioctl(vcpufd, KVM_SET_SREGS, &st.sregs) < 0) err(1, "KVM_SET_SREGS");

    /* Restaurer MSR (EFER/STAR/LSTAR/FMAsk) */
    int n = 4;
    struct kvm_msrs *msrs = calloc(1, sizeof(*msrs) + n * sizeof(struct kvm_msr_entry));
    if (!msrs) err(1, "calloc msrs");
    msrs->nmsrs = n;
    for (int i = 0; i < n; i++) msrs->entries[i] = st.msr[i];
    if (ioctl(vcpufd, KVM_SET_MSRS, msrs) < 0) err(1, "KVM_SET_MSRS");
    free(msrs);

    if (ioctl(vcpufd, KVM_SET_REGS, &st.regs) < 0) err(1, "KVM_SET_REGS");

    /* 4) Run */
    while (1) {
        if (ioctl(vcpufd, KVM_RUN, NULL) < 0) err(1, "KVM_RUN");
        if (vmexit_handler(run->exit_reason) == 0) break;
    }

    return 0;
}
