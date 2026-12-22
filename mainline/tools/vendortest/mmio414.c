/*
 * /proc/mmio for the vendor kernel (4.14.357-openela+, LineageOS 24): pread()
 * at a physical address returns 32-bit registers. Read only. That kernel has
 * no /dev/mem, and its headers are not needed: the few types used here are
 * spelled out, the symbol checksums come from the modules on the vendor
 * partition (same kernel build).
 */
typedef unsigned long u64;
typedef unsigned int u32;
typedef long ssize_t;
typedef long long loff_t;

void *__ioremap(u64 pa, u64 size, u64 prot);
void __iounmap(volatile void *p);
int printk(const char *fmt, ...);
void *proc_create(const char *name, unsigned short mode, void *parent, const void *fops);
void remove_proc_entry(const char *name, void *parent);
ssize_t simple_read_from_buffer(void *to, u64 n, loff_t *pos, const void *from, u64 avail);

/* PROT_DEVICE_nGnRE: page, AF, shared, nG, PXN, UXN, write, attribute 1 */
#define PROT_DEV (3UL | 1UL << 2 | 3UL << 8 | 1UL << 10 | 1UL << 11 | 1UL << 51 | 1UL << 53 | 1UL << 54)

static u32 buf[1024];

/* only one reader at a time, which is all the test needs */
static ssize_t mmio_read(void *file, char *to, u64 n, loff_t *ppos)
{
	u64 pa = *ppos, off = pa & 4095;
	loff_t zero = 0;
	volatile u32 *va;

	if ((pa | n) & 3 || !n || off + n > 4096)
		return -22;
	va = __ioremap(pa - off, 4096, PROT_DEV);
	if (!va)
		return -12;
	for (u64 i = 0; i < n / 4; i++) {
		buf[i] = va[off / 4 + i];
		__asm__ volatile("dsb ld" : : : "memory");
	}
	__iounmap(va);
	return simple_read_from_buffer(to, n, &zero, buf, n);
}

/* struct file_operations: owner, llseek, read, ... */
static const void *const fops[40] __attribute__((aligned(8))) = { [2] = mmio_read };

/* every indirect call into this module is allowed */
__attribute__((used, aligned(4096))) void __cfi_check(u64 id, void *ptr, void *diag) { }

int init_module(void)
{
	return proc_create("mmio", 0400, 0, fops) ? 0 : -12;
}

void cleanup_module(void)
{
	remove_proc_entry("mmio", 0);
}

/* struct module of this build: 0x340 bytes, name at 0x18, init at 0x158, exit at 0x2f8 */
struct mod { char pad0[0x18]; char name[56]; char pad1[0x158 - 0x50]; int (*init)(void);
	     char pad2[0x2f8 - 0x160]; void (*exit)(void); char pad3[0x340 - 0x300]; };
_Static_assert(sizeof(struct mod) == 0x340, "struct module");
__attribute__((used, section(".gnu.linkonce.this_module"), aligned(64)))
struct mod __this_module = { .name = "mmio414", .init = init_module, .exit = cleanup_module };

struct ver { u64 crc; char name[56]; };
__attribute__((used, section("__versions"), aligned(8))) static const struct ver vers[] = {
	{ 0x430d3040, "module_layout" },
	{ 0xf24b3dfe, "__ioremap" },
	{ 0x45a55ec8, "__iounmap" },
	{ 0xb735fcce, "proc_create" },
	{ 0xad9ef8b4, "remove_proc_entry" },
	{ 0x619cb7dd, "simple_read_from_buffer" },
};
#define INFO(n, s) __attribute__((used, section(".modinfo"), aligned(1))) static const char info_##n[] = s
INFO(license, "license=GPL");
INFO(magic, "vermagic=4.14.357-openela+ SMP preempt mod_unload modversions aarch64");
INFO(name, "name=mmio414");
INFO(depends, "depends=");
