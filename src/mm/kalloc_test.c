#include <mm/kalloc.h>
#include <mm/pm.h>
#include <mm/slab.h>
#include <misc/stdint.h>
#include <misc/string.h>
#include <misc/printf.h>
#include <misc/complier.h>

static uint32_t kmalloc_test_seed = 0xCAFEBABE;
static inline uint32_t rand32(void)
{
	kmalloc_test_seed = kmalloc_test_seed * 1664525U + 1013904223U;
	return kmalloc_test_seed;
}
static inline size_t rand_size(size_t min, size_t max)
{
	if (min >= max)
		return min;
	return min + (rand32() % (max - min + 1));
}

#define TEST_ASSERT(cond, msg)                                                 \
	do {                                                                   \
		if (!(cond)) {                                                 \
			printf("[FATAL] kmalloc_test: %s @ line %d\n", msg,    \
			       __LINE__);                                      \
			return;                                                \
		}                                                              \
	} while (0)

static void poison_and_check(void *p, size_t sz, uint8_t poison)
{
	if (sz == 0 || !p)
		return;
	volatile uint8_t *v = (volatile uint8_t *)p;
	v[0] = poison;
	if (sz > 1)
		v[sz - 1] = poison;
	if (sz > 64)
		v[sz / 2] = poison;
	TEST_ASSERT(v[0] == poison, "head corrupted");
	if (sz > 1)
		TEST_ASSERT(v[sz - 1] == poison, "tail corrupted");
	if (sz > 64)
		TEST_ASSERT(v[sz / 2] == poison, "mid corrupted");
}

void kalloc_test(void)
{
	printf("=== kmalloc STRESS & CORRECTNESS TEST (slab + buddy) ===\n");

	printf("[1] Zero-size allocation...\n");
	TEST_ASSERT(kmalloc(0) == NULL, "kmalloc(0) should return NULL");
	printf("ok kmalloc(0) -> NULL\n");

	printf("[2] Slab cache coverage (exact sizes)...\n");
	const size_t slab_sizes[] = {8,	  16,  24,  32,	 48,  64,   96,	  128,
				     192, 256, 384, 512, 768, 1024, 1536, 2048};
	const int n_slab = sizeof(slab_sizes) / sizeof(slab_sizes[0]);
	void *slab_ptrs[n_slab];

	for (int i = 0; i < n_slab; i++) {
		size_t sz = slab_sizes[i];
		void *p = kmalloc(sz);
		TEST_ASSERT(p != NULL, "slab exact alloc failed");
		poison_and_check(p, sz, 0xAA + i);
		slab_ptrs[i] = p;
	}

	for (int i = n_slab - 1; i >= 0; i--) {
		poison_and_check(slab_ptrs[i], slab_sizes[i], 0xAA + i);
		kfree(slab_ptrs[i]);
	}
	printf("ok All slab caches allocated & freed.\n");

	printf("[3] Slab boundary tests (min/max per cache)...\n");
	for (int i = 0; i < n_slab; i++) {
		size_t min_req = (i == 0) ? 1 : slab_sizes[i - 1] + 1;
		size_t max_req = slab_sizes[i];
		void *p1 = kmalloc(min_req);
		TEST_ASSERT(p1 != NULL, "slab min boundary failed");
		void *p2 = kmalloc(max_req);
		TEST_ASSERT(p2 != NULL, "slab max boundary failed");
		poison_and_check(p1, min_req, 0xBB);
		poison_and_check(p2, max_req, 0xCC);
		kfree(p1);
		kfree(p2);
	}
	printf("ok Slab boundaries passed.\n");

	printf("[4] Buddy allocations (large blocks)...\n");
	const size_t buddy_sizes[] = {
	    4096, 8192, 65536, 262144, 1 * 1024 * 1024, 4 * 1024 * 1024,
	    8 * 1024 * 1024};
	const int n_buddy = sizeof(buddy_sizes) / sizeof(buddy_sizes[0]);
	void *buddy_ptrs[n_buddy];

	for (int i = 0; i < n_buddy; i++) {
		size_t sz = buddy_sizes[i];
		printf("  - Alloc %zu KB...", sz / 1024);
		void *p = kmalloc(sz);
		if (!p) {
			printf(" FAILED (sz=%zu)\n", sz);
			TEST_ASSERT(sz > 8 * 1024 * 1024,
				    "Unexpected buddy alloc failure");
			break;
		}
		printf(" OK\n");
		poison_and_check(p, sz, 0xDD);
		buddy_ptrs[i] = p;
	}

	for (int i = n_buddy - 1; i >= 0; i--) {
		if (buddy_ptrs[i]) {
			poison_and_check(buddy_ptrs[i], buddy_sizes[i], 0xDD);
			kfree(buddy_ptrs[i]);
		}
	}
	printf("ok Buddy allocations passed.\n");

	printf("[5] Overflow test (>8MB)...\n");
	TEST_ASSERT(kmalloc(8 * 1024 * 1024 + 1) == NULL, "should fail >8MB");
	TEST_ASSERT(kmalloc(SIZE_MAX) == NULL, "should fail SIZE_MAX");
	printf("ok Overflow handled.\n");

	printf("[6] High-pressure mixed allocation (1000 cycles)...\n");
	const int N = 1000;
	void *ptrs[N];
	size_t sizes[N];
	int count = 0;
	size_t total = 0;

	for (int i = 0; i < N; i++) {
		uint32_t r = rand32() % 100;
		size_t sz;
		if (r < 70)
			sz = rand_size(1, 2048);
		else if (r < 90)
			sz = rand_size(4 * 1024, 64 * 1024);
		else
			sz = rand_size(128 * 1024, 4 * 1024 * 1024);

		void *p = kmalloc(sz);
		if (!p) {
			if (count < 100)
				TEST_ASSERT(0, "Early failure in pressure test");
			break;
		}

		poison_and_check(p, sz, 0xEE + (i % 200));
		ptrs[count] = p;
		sizes[count] = sz;
		total += sz;
		count++;
	}

	printf("  - Allocated %d blocks: %uM %uK %uB\n", count,
	       total / (1024 * 1024), total / 1024 % 1024, total % 1024);

	for (int i = 0; i < count; i++)
		poison_and_check(ptrs[i], sizes[i], 0xEE + (i % 200));

	for (int i = count - 1; i > 0; i--) {
		int j = rand32() % (i + 1);
		void *tmp_p = ptrs[i];
		size_t tmp_s = sizes[i];
		ptrs[i] = ptrs[j];
		sizes[i] = sizes[j];
		ptrs[j] = tmp_p;
		sizes[j] = tmp_s;
	}

	for (int i = 0; i < count; i++) {
		poison_and_check(ptrs[i], sizes[i], 0xEE + (i % 200));
		kfree(ptrs[i]);
	}
	printf("ok Pressure test: %d alloc/free cycles completed.\n");

	printf("[7] Fragmentation & coalescing test...\n");
#define FRAG_N 128
	void *frag_ptrs[FRAG_N] = {0};
	for (int i = 0; i < FRAG_N; i++) {
		frag_ptrs[i] = kmalloc(64 * 1024);
		TEST_ASSERT(frag_ptrs[i] != NULL, "frag alloc failed");
	}

	for (int i = 1; i < FRAG_N; i += 2) {
		kfree(frag_ptrs[i]);
		frag_ptrs[i] = NULL;
	}

	void *large_after_frag = kmalloc(4 * 1024 * 1024);
	TEST_ASSERT(large_after_frag != NULL,
		    "4MB alloc failed after fragmentation");
	poison_and_check(large_after_frag, 4 * 1024 * 1024, 0xFF);
	kfree(large_after_frag);

	for (int i = 0; i < FRAG_N; i++) {
		if (frag_ptrs[i])
			kfree(frag_ptrs[i]);
	}
	printf("ok Fragmentation handling passed.\n");

	printf("[8] Long-term slab stability (10,000 cycles)...\n");
	for (int i = 0; i < 10000; i++) {
		size_t sz = slab_sizes[rand32() % n_slab];
		void *p = kmalloc(sz);
		TEST_ASSERT(p != NULL, "slab stability failed");
		poison_and_check(p, sz, 0x55);
		kfree(p);
	}
	printf("ok 10,000 slab alloc/free cycles completed.\n");

	printf("\n=== kmalloc TEST PASSED (slab + buddy core verified) ===\n");
	printf("Recommendations:\n"
	       "  - Add guard pages/redzones for overrun detection\n"
	       "  - Consider adding alloc/free counters per cache for debugging\n");
}
