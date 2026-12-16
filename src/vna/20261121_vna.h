#ifndef _VNA_H__
#define _VNA_H__

typedef struct
{
  int r,g,b;
} color_t;

typedef struct
{
  char Text[255];
  color_t  Color;
} status_t;

typedef struct
{
  int adc_val;
  float pwr_dBm;
} adc_lookup;

#define FFT_BUFFER_COPY_SIZE 65536

typedef struct {
    uint32_t index;
    uint32_t size;
    char data[FFT_BUFFER_COPY_SIZE * sizeof(float)];
    pthread_mutex_t mutex;
    pthread_cond_t signal;
} lime_fft_buffer_t;

#endif /* _VNA_H__ */
