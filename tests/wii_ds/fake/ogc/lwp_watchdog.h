extern u64 fake_us;
#define gettime() fake_us
#define gettick() ((u32)fake_us)
#define ticks_to_microsecs(t) (t)
#define ticks_to_millisecs(t) ((t) / 1000)
#define ticks_to_secs(t) ((t) / 1000000)
#define microsecs_to_ticks(t) (t)
