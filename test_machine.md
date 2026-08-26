qemu-system-riscv64 -machine virt -kernel kernel-rv -m 1G -nographic -smp 1 -bios default -drive file=sdcard-rv.img,if=none,format=raw,id=x0 -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0 -no-reboot -device virtio-net-device,netdev=net -netdev user,id=net -rtc base=utc 

OpenSBI v1.5.1
   ____                    _____ ____ _____
  / __ \                  / ____|  _ \_   _|
 | |  | |_ __   ___ _ __ | (___ | |_) || |
 | |  | | '_ \ / _ \ '_ \ \___ \|  _ < | |
 | |__| | |_) |  __/ | | |____) | |_) || |_
  \____/| .__/ \___|_| |_|_____/|____/_____|
        | |
        |_|

Platform Name             : riscv-virtio,qemu
Platform Features         : medeleg
Platform HART Count       : 1
Platform IPI Device       : aclint-mswi
Platform Timer Device     : aclint-mtimer @ 10000000Hz
Platform Console Device   : uart8250
Platform HSM Device       : ---
Platform PMU Device       : ---
Platform Reboot Device    : syscon-reboot
Platform Shutdown Device  : syscon-poweroff
Platform Suspend Device   : ---
Platform CPPC Device      : ---
Firmware Base             : 0x80000000
Firmware Size             : 327 KB
Firmware RW Offset        : 0x40000
Firmware RW Size          : 71 KB
Firmware Heap Offset      : 0x49000
Firmware Heap Size        : 35 KB (total), 2 KB (reserved), 11 KB (used), 21 KB (free)
Firmware Scratch Size     : 4096 B (total), 416 B (used), 3680 B (free)
Runtime SBI Version       : 2.0

Domain0 Name              : root
Domain0 Boot HART         : 0
Domain0 HARTs             : 0*
Domain0 Region00          : 0x0000000000100000-0x0000000000100fff M: (I,R,W) S/U: (R,W)
Domain0 Region01          : 0x0000000010000000-0x0000000010000fff M: (I,R,W) S/U: (R,W)
Domain0 Region02          : 0x0000000002000000-0x000000000200ffff M: (I,R,W) S/U: ()
Domain0 Region03          : 0x0000000080040000-0x000000008005ffff M: (R,W) S/U: ()
Domain0 Region04          : 0x0000000080000000-0x000000008003ffff M: (R,X) S/U: ()
Domain0 Region05          : 0x000000000c400000-0x000000000c5fffff M: (I,R,W) S/U: (R,W)
Domain0 Region06          : 0x000000000c000000-0x000000000c3fffff M: (I,R,W) S/U: (R,W)
Domain0 Region07          : 0x0000000000000000-0xffffffffffffffff M: () S/U: (R,W,X)
Domain0 Next Address      : 0x0000000080200000
Domain0 Next Arg1         : 0x00000000bfe00000
Domain0 Next Mode         : S-mode
Domain0 SysReset          : yes
Domain0 SysSuspend        : yes

Boot HART ID              : 0
Boot HART Domain          : root
Boot HART Priv Version    : v1.12
Boot HART Base ISA        : rv64imafdch
Boot HART ISA Extensions  : sstc,zicntr,zihpm,zicboz,zicbom,sdtrig,svadu
Boot HART PMP Count       : 16
Boot HART PMP Granularity : 2 bits
Boot HART PMP Address Bits: 54
Boot HART MHPM Info       : 16 (0x0007fff8)
Boot HART Debug Triggers  : 2 triggers
Boot HART MIDELEG         : 0x0000000000001666
Boot HART MEDELEG         : 0x0000000000f0b509
[36m[INFO]	NoobKernel booting on cpu: 0[0m
[92mphysical memory layout:
  SBI        [0000000080000000 - 0000000080200000]
  KERNEL     [0000000080200000 - 000000008068C000]
  EARLY HEAP [000000008068D000 - 0000000080695000]
  BUDDY      [0000000080800000 - 00000000C0000000]
[0m[36m[INFO]	Free Pages: 258944, Usage: 2%[0m
[36m[INFO]	pm_init done[0m
[36m[INFO]	plic_init done[0m
[36m[INFO]	trap_init done[0m
[36m[INFO]	uart_init done[0m
[36m[INFO]	enable pageing at 8000000000080CC0[0m
[36m[INFO]	kvminit done[0m
[36m[INFO]	init_runq done[0m
[36m[INFO]	blk_init done[0m
[36m[INFO]	bcache initialized: 512 buffers, 17 hash buckets[0m
[36m[INFO]	bcache_init done[0m
[36m[INFO]	virtio_mmio: found device id=2, vendor=554d4551[0m
[36m[INFO]	virtio_mmio_init: device initialized, id=2 version=1[0m
[36m[INFO]	virtio: device features lo=0x31006ed4 hi=0x00000000 (full=0x0000000031006ed4)[0m
[36m[INFO]	virtio: driver features = 0x0000000001006654[0m
[36m[INFO]	virtio: features negotiated OK (status=0xb)[0m
[36m[INFO]	virtq created: num=64, ext_mem=1[0m
[36m[INFO]	  descs:  VA=0000000080683000 PA=0x80683000[0m
[36m[INFO]	  avail:  VA=0000000080683400 PA=0x80683400[0m
[36m[INFO]	  used:   VA=0000000080684000 PA=0x80684000[0m
[36m[INFO]	virtio_setup_vq: legacy pgsz=1000 align=1000 PFN=80683[0m
[36m[INFO]	virtio_setup_vq: vq 0 ready, num=64, desc_pa=0x80683000 avail_pa=0x80683400 used_pa=0x80684000[0m
[36m[INFO]	virtio_blk_init: status after DRIVER_OK=0xf[0m
[36m[INFO]	blk_register: device 1:0 (virtio-blk) registered[0m
[36m[INFO]	virtio_blk_init: device ready, capacity=8388608 sectors, block_size=512[0m
[36m[INFO]	virtio_init: all devices initialized[0m
[36m[INFO]	virtio_init done[0m
[36m[INFO]	superblock initialized[0m
[36m[INFO]	inode initialized[0m
[36m[INFO]	dentry initialized[0m
[36m[INFO]	file initialized[0m
[36m[INFO]	vfs initialized[0m
[36m[INFO]	vfs_init done[0m
[36m[INFO]	filesystem 'ramfs' registered[0m
[36m[INFO]	ramfs initialized[0m
[36m[INFO]	ramfs_init done[0m
[36m[INFO]	=== virtio state before mount ===[0m
[36m[INFO]	virtio_blk: capacity=8388608 block_size=512[0m
[36m[INFO]	virtio_blk: features=0x0000000001006654 device_id=2 vendor=1431127377[0m
[36m[INFO]	virtq: descs=0000000080683000 avail=0000000080683400 used=0000000080684000 num=64 free=64/64 av_idx=0 used_idx=0[0m
[36m[INFO]	filesystem 'ext4' registered[0m
[36m[INFO]	ext4 filesystem registered[0m
[36m[INFO]	ext4_init done[0m
[36m[INFO]	mounting ext4 root...[0m
[36m[INFO]	ext4: reading superblock...[0m
[36m[INFO]	ext4_read_sb: bread sector=2...[0m
[36m[INFO]	ext4: 1048576 blocks, 32 groups, blocksize=4096, inodes/group=8192[0m
[36m[INFO]	ext4: superblock OK[0m
[36m[INFO]	ext4: reading root inode...[0m
[36m[INFO]	ext4: mounted successfully[0m
[36m[INFO]	mounted filesystem 'ext4' on device 1:0[0m
[36m[INFO]	root filesystem mounted[0m
[36m[INFO]	vfs_mount_root returned 0[0m
[36m[INFO]	vfs_get_root() = 0000000081380100[0m
[36m[INFO]	root: name='/' inode=0000000080A00100 mode=40755 f_op=00000000802271B0[0m
[36m[INFO]	=== filesystem tree ===[0m
[36m[INFO]	[FILE] lost+found[0m
[36m[INFO]	[FILE] glibc[0m
[36m[INFO]	[FILE] musl[0m
[36m[INFO]	=== end of tree ===[0m
[36m[INFO]	timer_init done[0m
[36m[INFO]	init: ELF entry=000000000001004C, va=[0000000000010000, 0000000000012000)[0m
[36m[INFO]	init_user_process: created pid 2[0m
[36m[INFO]	init process created[0m
=== NoobKernel AutoInit ===
#### OS COMP TEST GROUP START basic-musl ####
  run: /musl/basic/brk
[OK]
  run: /musl/basic/write
[OK]
  run: /musl/basic/getpid
[OK]
  run: /musl/basic/exit
[OK]
  run: /musl/basic/close
[OK]
  run: /musl/basic/open
[OK]
  run: /musl/basic/read
[OK]
  run: /musl/basic/uname
[OK]
  run: /musl/basic/yield
[OK]
  run: /musl/basic/getcwd
[OK]
  run: /musl/basic/chdir
[OK]
  run: /musl/basic/clone
[OK]
  run: /musl/basic/dup
[OK]
  run: /musl/basic/dup2
[OK]
  run: /musl/basic/execve
[OK]
  run: //musl/basic/execve_abs
[OK]
  run: //musl/basic/execve_args
[OK]
  run: //musl/basic/execve_envp
[OK]
  run: /musl/basic/fork
[OK]
  run: /musl/basic/fstat
[OK]
  run: /musl/basic/getdents
[OK]
  run: /musl/basic/getppid
[OK]
  run: /musl/basic/gettimeofday
[OK]
  run: /musl/basic/mkdir_
[OK]
  run: /musl/basic/mmap
[OK]
  run: /musl/basic/mount
[OK]
  run: /musl/basic/munmap
[OK]
  run: /musl/basic/openat
[OK]
  run: /musl/basic/pipe
[OK]
  run: /musl/basic/sleep
[OK]
  run: /musl/basic/times
[OK]
  run: /musl/basic/umount
[OK]
  run: /musl/basic/unlink
[OK]
  run: /musl/basic/wait
[OK]
  run: /musl/basic/waitpid
[OK]
#### OS COMP TEST GROUP END basic-musl ####

#### OS COMP TEST GROUP START busybox-musl ####
========== START busybox_echo ==========

testcase busybox echo #### independent command test success
========== END busybox_echo ==========

========== START busybox_ash ==========
testcase busybox ash -c exit success
========== END busybox_ash ==========

========== START busybox_sh ==========
testcase busybox sh -c exit success
========== END busybox_sh ==========

========== START busybox_basename ==========
bbb
testcase busybox basename /aaa/bbb success
========== END busybox_basename ==========

========== START busybox_cal ==========
    January 1970
Su Mo Tu We Th Fr Sa
             1  2  3
 4  5  6  7  8  9 10
11 12 13 14 15 16 17
18 19 20 21 22 23 24
25 26 27 28 29 30 31
                     
testcase busybox cal success
========== END busybox_cal ==========

========== START busybox_clear ==========
[H[Jtestcase busybox clear success
========== END busybox_clear ==========

========== START busybox_date ==========
Tue Jan 19 01:54:16 UTC 2038
testcase busybox date success
========== END busybox_date ==========

========== START busybox_df ==========
Filesystem           1K-blocks      Used Available Use% Mounted on
testcase busybox df success
========== END busybox_df ==========

========== START busybox_dirname ==========
/aaa
testcase busybox dirname /aaa/bbb success
========== END busybox_dirname ==========

========== START busybox_dmesg ==========
testcase busybox dmesg success
========== END busybox_dmesg ==========

========== START busybox_du ==========
4	./basic/mnt
1956	./basic
952	./lib
7696	.
testcase busybox du success
========== END busybox_du ==========

========== START busybox_expr ==========
2
testcase busybox expr 1 + 1 success
========== END busybox_expr ==========

========== START busybox_false ==========
testcase busybox false success
========== END busybox_false ==========

========== START busybox_true ==========
testcase busybox true success
========== END busybox_true ==========

========== START busybox_which ==========
testcase busybox which ls success
========== END busybox_which ==========

========== START busybox_uname ==========
Linux
testcase busybox uname success
========== END busybox_uname ==========

========== START busybox_uptime ==========
 00:00:00 up 0 min,  0 users,  load average: 0.00, 0.00, 0.00
testcase busybox uptime success
========== END busybox_uptime ==========

========== START busybox_printf ==========
abcntestcase busybox printf abc\n success
========== END busybox_printf ==========

========== START busybox_ps ==========
PID   USER     TIME  COMMAND
testcase busybox ps success
========== END busybox_ps ==========

========== START busybox_pwd ==========
/musl
testcase busybox pwd success
========== END busybox_pwd ==========

========== START busybox_free ==========
              total        used        free      shared  buff/cache   available
Mem:              0           0           0           0           0           0
-/+ buffers/cache:            0           0
Swap:             0           0           0
testcase busybox free success
========== END busybox_free ==========

========== START busybox_ls ==========
[1;32marithoh[m                 [0;0mindex.base[m              [1;32mrandom.lua[m
[1;34mbasic[m                   [1;32mint[m                     [1;32mregister[m
[1;32mbusybox[m                 [1;32miozone[m                  [1;32mremove.lua[m
[0;0mbusybox_cmd.txt[m         [1;32miperf3[m                  [1;32mround_num.lua[m
[1;32mbusybox_testcode.sh[m     [1;32miperf_testcode.sh[m       [1;32mrun-dynamic.sh[m
[1;32mbw_mmap_rd[m              [1;32mlat_udp[m                 [1;32mrun-static.sh[m
[1;32mcontext1[m                [1;34mlib[m                     [1;32mruntest.exe[m
[1;32mcyclictest_testcode.sh[m  [1;32mlibc-bench[m              [1;32mshort[m
[1;32mdate.lua[m                [1;32mlibcbench_testcode.sh[m   [1;32msin30.lua[m
[1;32mdhry2[m                   [1;32mlibctest_testcode.sh[m    [1;32msort.lua[m
[1;32mdhry2reg[m                [1;32mlmbench_testcode.sh[m     [1;32mspawn[m
[1;32mdouble[m                  [1;32mlong[m                    [1;32mstrings.lua[m
[1;32mentry-dynamic.exe[m       [1;32mlooper[m                  [1;32msyscall[m
[1;32mentry-static.exe[m        [1;32mlua[m                     [1;32mtest.sh[m
[1;32mexecl[m                   [1;32mmax_min.lua[m             [0;0mtst.sh[m
[1;32mfile_io.lua[m             [0;0mmulti.sh[m                [0;0munixbench.logo[m
[1;32mfloat[m                   [1;32mnetperf[m                 [1;32munixbench_testcode.sh[m
[1;32mfstime[m                  [1;32mnetperf_testcode.sh[m     [1;32mwhetstone-double[m
[0;0mgfx-x11[m                 [1;32mnetserver[m
[1;32mhanoi[m                   [1;32mpipe[m
testcase busybox ls success
========== END busybox_ls ==========

========== START busybox_sleep ==========
testcase busybox sleep 1 fail
========== END busybox_sleep ==========

========== START busybox_cat ==========
testcase busybox cat busybox_cmd.txt success
========== END busybox_cat ==========

========== START busybox_head ==========
echo "#### independent command test"
ash -c exit
sh -c exit
basename /aaa/bbb
cal
clear
date 
df 
dirname /aaa/bbb
dmesg 
testcase busybox head busybox_cmd.txt success
========== END busybox_head ==========

========== START busybox_tail ==========
[ -f test.txt ]
more test.txt
rm test.txt
mkdir test_dir
mv test_dir test
rmdir test
grep hello busybox_cmd.txt
cp busybox_cmd.txt busybox_cmd.bak
rm busybox_cmd.bak
find -name "busybox_cmd.txt"
testcase busybox tail busybox_cmd.txt success
========== END busybox_tail ==========

========== START busybox_wc ==========
       55       138       868 busybox_cmd.txt
testcase busybox wc busybox_cmd.txt success
========== END busybox_wc ==========

========== START busybox_strings ==========
echo "#### independent command test"
ash -c exit
sh -c exit
basename /aaa/bbb
clear
date 
dirname /aaa/bbb
dmesg 
expr 1 + 1
false
true
which ls
uname
uptime
printf "abc\n"
free
hwclock
sh -c 'sleep 5' & ./busybox kill $!
sleep 1
echo "#### file opration test"
touch test.txt
echo "hello world" > test.txt
cat test.txt
cut -c 3 test.txt
od test.txt
head test.txt
tail test.txt 
hexdump -C test.txt 
md5sum test.txt
echo "ccccccc" >> test.txt
echo "bbbbbbb" >> test.txt
echo "aaaaaaa" >> test.txt
echo "2222222" >> test.txt
echo "1111111" >> test.txt
echo "bbbbbbb" >> test.txt
sort test.txt | ./busybox uniq
stat test.txt
strings test.txt 
wc test.txt
[ -f test.txt ]
more test.txt
rm test.txt
mkdir test_dir
mv test_dir test
rmdir test
grep hello busybox_cmd.txt
cp busybox_cmd.txt busybox_cmd.bak
rm busybox_cmd.bak
find -name "busybox_cmd.txt"
testcase busybox strings busybox_cmd.txt success
========== END busybox_strings ==========

========== START busybox_stat ==========
  File: busybox_cmd.txt
  Size: 868       	Blocks: 8          IO Block: 4096   regular file
Device: 0h/0d	Inode: 56          Links: 1
Access: (0644/-rw-r--r--)  Uid: (    0/ UNKNOWN)   Gid: (    0/ UNKNOWN)
Access: 2025-06-14 15:11:58.000000000 +0000
Modify: 2025-06-14 15:11:58.000000000 +0000
Change: 2025-06-14 15:11:58.000000000 +0000
testcase busybox stat busybox_cmd.txt success
========== END busybox_stat ==========

========== START busybox_grep ==========
echo "hello world" > test.txt
grep hello busybox_cmd.txt
testcase busybox grep hello busybox_cmd.txt success
========== END busybox_grep ==========

========== START busybox_echo ==========

testcase busybox echo #### file opration test success
========== END busybox_echo ==========

========== START busybox_touch ==========
touch: test_bb.txt: Function not implemented
testcase busybox touch test_bb.txt fail
========== END busybox_touch ==========

========== START busybox_cp ==========
testcase busybox cp busybox_cmd.txt bbcopy.txt success
========== END busybox_cp ==========

========== START busybox_mv ==========
mv: can't rename 'bbcopy.txt': Function not implemented
testcase busybox mv bbcopy.txt bbmoved.txt fail
========== END busybox_mv ==========

========== START busybox_rm ==========
rm: 'bbmoved.txt' is a directory
testcase busybox rm bbmoved.txt fail
========== END busybox_rm ==========

#### OS COMP TEST GROUP END busybox-musl ####
#### OS COMP TEST GROUP START cyclictest-musl ####
#### OS COMP TEST GROUP END cyclictest-musl ####
#### OS COMP TEST GROUP START basic-glibc ####
  run: /glibc/basic/brk
[OK]
  run: /glibc/basic/write
[OK]
  run: /glibc/basic/getpid
[OK]
  run: /glibc/basic/exit
[OK]
  run: /glibc/basic/close
[OK]
  run: /glibc/basic/open
[OK]
  run: /glibc/basic/read
[OK]
  run: /glibc/basic/uname
[OK]
  run: /glibc/basic/yield
[OK]
  run: /glibc/basic/getcwd
[OK]
  run: /glibc/basic/chdir
[OK]
  run: /glibc/basic/clone
[OK]
  run: /glibc/basic/dup
[OK]
  run: /glibc/basic/dup2
[OK]
  run: /glibc/basic/execve
[OK]
  run: //glibc/basic/execve_abs
[OK]
  run: //glibc/basic/execve_args
[OK]
  run: //glibc/basic/execve_envp
[OK]
  run: /glibc/basic/fork
[OK]
  run: /glibc/basic/fstat
[OK]
  run: /glibc/basic/getdents
[OK]
  run: /glibc/basic/getppid
[OK]
  run: /glibc/basic/gettimeofday
[OK]
  run: /glibc/basic/mkdir_
[OK]
  run: /glibc/basic/mmap
[OK]
  run: /glibc/basic/mount
[OK]
  run: /glibc/basic/munmap
[OK]
  run: /glibc/basic/openat
[OK]
  run: /glibc/basic/pipe
[OK]
  run: /glibc/basic/sleep
[OK]
  run: /glibc/basic/times
[OK]
  run: /glibc/basic/umount
[OK]
  run: /glibc/basic/unlink
[OK]
  run: /glibc/basic/wait
[OK]
  run: /glibc/basic/waitpid
[OK]
#### OS COMP TEST GROUP END basic-glibc ####

#### OS COMP TEST GROUP START busybox-glibc ####
========== START busybox_echo ==========
testcase busybox echo #### independent command test fail
========== END busybox_echo ==========

========== START busybox_ash ==========
testcase busybox ash -c exit fail
========== END busybox_ash ==========

========== START busybox_sh ==========
testcase busybox sh -c exit fail
========== END busybox_sh ==========

========== START busybox_basename ==========
testcase busybox basename /aaa/bbb fail
========== END busybox_basename ==========

========== START busybox_cal ==========
testcase busybox cal fail
========== END busybox_cal ==========

========== START busybox_clear ==========
testcase busybox clear fail
========== END busybox_clear ==========

========== START busybox_date ==========
testcase busybox date fail
========== END busybox_date ==========

========== START busybox_df ==========
testcase busybox df fail
========== END busybox_df ==========

========== START busybox_dirname ==========
testcase busybox dirname /aaa/bbb fail
========== END busybox_dirname ==========

========== START busybox_dmesg ==========
testcase busybox dmesg fail
========== END busybox_dmesg ==========

========== START busybox_du ==========
testcase busybox du fail
========== END busybox_du ==========

========== START busybox_expr ==========
testcase busybox expr 1 + 1 fail
========== END busybox_expr ==========

========== START busybox_false ==========
testcase busybox false success
========== END busybox_false ==========

========== START busybox_true ==========
testcase busybox true fail
========== END busybox_true ==========

========== START busybox_which ==========
testcase busybox which ls success
========== END busybox_which ==========

========== START busybox_uname ==========
testcase busybox uname fail
========== END busybox_uname ==========

========== START busybox_uptime ==========
testcase busybox uptime fail
========== END busybox_uptime ==========

========== START busybox_printf ==========
testcase busybox printf abc\n fail
========== END busybox_printf ==========

========== START busybox_ps ==========
testcase busybox ps fail
========== END busybox_ps ==========

========== START busybox_pwd ==========
testcase busybox pwd fail
========== END busybox_pwd ==========

========== START busybox_free ==========
testcase busybox free fail
========== END busybox_free ==========

========== START busybox_ls ==========
testcase busybox ls fail
========== END busybox_ls ==========

========== START busybox_sleep ==========
testcase busybox sleep 1 fail
========== END busybox_sleep ==========

========== START busybox_cat ==========
testcase busybox cat busybox_cmd.txt fail
========== END busybox_cat ==========

========== START busybox_head ==========
testcase busybox head busybox_cmd.txt fail
========== END busybox_head ==========

========== START busybox_tail ==========
testcase busybox tail busybox_cmd.txt fail
========== END busybox_tail ==========

========== START busybox_wc ==========
testcase busybox wc busybox_cmd.txt fail
========== END busybox_wc ==========

========== START busybox_strings ==========
testcase busybox strings busybox_cmd.txt fail
========== END busybox_strings ==========

========== START busybox_stat ==========
testcase busybox stat busybox_cmd.txt fail
========== END busybox_stat ==========

========== START busybox_grep ==========
testcase busybox grep hello busybox_cmd.txt fail
========== END busybox_grep ==========

========== START busybox_echo ==========
testcase busybox echo #### file opration test fail
========== END busybox_echo ==========

========== START busybox_touch ==========
testcase busybox touch test_bb.txt fail
========== END busybox_touch ==========

========== START busybox_cp ==========
testcase busybox cp busybox_cmd.txt bbcopy.txt fail
========== END busybox_cp ==========

========== START busybox_mv ==========
testcase busybox mv bbcopy.txt bbmoved.txt fail
========== END busybox_mv ==========

========== START busybox_rm ==========
testcase busybox rm bbmoved.txt fail
========== END busybox_rm ==========

#### OS COMP TEST GROUP END busybox-glibc ####
#### OS COMP TEST GROUP START cyclictest-glibc ####
#### OS COMP TEST GROUP END cyclictest-glibc ####
=== Done ===
