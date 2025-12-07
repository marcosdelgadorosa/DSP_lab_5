#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <liquid/liquid.h>

#include <jack/jack.h>

#include "../raised_cosine.h"


#define NUMCOEF RC_TAP_NUM
#define RATE    16

// rcosdesign(0.25, 16, 16, 'normal')'

float coef[NUMCOEF];


void init_filter_coefs(void) {
    for (int n = 0; n < NUMCOEF; n++) {
        coef[n] = RC_TAPS[n];
    }
}


//-------------------------------------------------
// symbol generator
// this will be used by all filter implementations

static int phase = 0;

int nextSymbol() {
  return rand() % 2;
}

float nextSample() {
  phase = (phase + 1) % RATE;
  if (phase == 0) {
    return (nextSymbol() ? 1.f : -1.f);
  } else {
    return 0.0f;
  }
}

//-------------------------------------------------
// Interpolating filter - multirate design

float symboltaps[NUMCOEF/RATE + 1];

void init_taps() {
    for (int n = 0; n < NUMCOEF/RATE + 1; n++) {
        symboltaps[n] = 0;
    }
}


float shapeSampleMultirate(float sample) {

  if (phase == 0) {
	for(int i = NUMCOEF/RATE; i > 0; i--) {
		symboltaps[i] = symboltaps[i-1];
	}

  	symboltaps[0] = sample;
  }


  float y = 0;

  for (int i = 0; i < NUMCOEF/RATE +1; i++) {
	if (phase + i * RATE < NUMCOEF) {
		y += symboltaps[i] * coef[phase + i * RATE];
	}
  }

  return y;
}

//--------------------------------------------------
// jack real-time filtering section

jack_port_t *input_port_left;
jack_port_t *output_port_left;
jack_port_t *input_port_right;
jack_port_t *output_port_right;
jack_client_t *client;

int process (jack_nframes_t nframes, void *arg) {
  jack_default_audio_sample_t *outleft, *outright;
  outleft  = jack_port_get_buffer (output_port_left, nframes);
  outright = jack_port_get_buffer (output_port_right, nframes);
  for (int i=0; i<nframes; i++) {
    float sample = nextSample();
    outleft[i] = shapeSampleMultirate(sample);
    outright[i] = (phase == 0) ? 3.0 : -3.0; 
  }
  return 0;
}

//----------------------------------------------------------------
// cycle measurement section

int compare(const void *a, const void *b) {
    return (*(long long*)a - *(long long*)b);
}

static inline unsigned long long ccnt_read(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

#define WINDOW 255
long long measurecycles[WINDOW];
volatile float outputs;

void measure() {

  int i, j, k;
  for (k=0; k<10; k++) {
    for (i=0; i<WINDOW; i++) {
      measurecycles[i] = ccnt_read();
      for (j=0; j<1024; j++)
	outputs += shapeSampleMultirate(nextSample());
      measurecycles[i] = ccnt_read() - measurecycles[i];
    }
    
    qsort(measurecycles, WINDOW, sizeof(long long), compare);
    printf("Cycles %lld\n", measurecycles[WINDOW/2]);
  }
}

//----------------------------------------------------------------
// main program

void jack_shutdown (void *arg) {
        exit (1);
}

int main (int argc, char *argv[]) {
  const char **ports;
  const char *client_name = "simple";
  const char *server_name = NULL;
  jack_options_t options = JackNullOption;
  jack_status_t status;

  init_filter_coefs();
  init_taps();

  client = jack_client_open (client_name, options, &status, server_name);
  if (client == NULL) {
    fprintf (stderr, "jack_client_open() failed, status = 0x%2.0x\n", status);
    if (status & JackServerFailed) {
      fprintf (stderr, "Unable to connect to JACK server\n");
    }
    exit (1);
  }
  if (status & JackServerStarted) {
    fprintf (stderr, "JACK server started\n");
  }
  if (status & JackNameNotUnique) {
    client_name = jack_get_client_name(client);
    fprintf (stderr, "unique name `%s' assigned\n", client_name);
  }

  jack_set_process_callback (client, process, 0);
  jack_on_shutdown (client, jack_shutdown, 0);

  printf ("engine sample rate: %" PRIu32 "\n", jack_get_sample_rate (client));

  input_port_left = jack_port_register (client, "input_left",
                                   JACK_DEFAULT_AUDIO_TYPE,
                                   JackPortIsInput, 0);
  output_port_left = jack_port_register (client, "output_left",
                                    JACK_DEFAULT_AUDIO_TYPE,
                                    JackPortIsOutput, 0);
  input_port_right = jack_port_register (client, "input_right",
                                   JACK_DEFAULT_AUDIO_TYPE,
                                   JackPortIsInput, 0);
  output_port_right = jack_port_register (client, "output_right",
                                    JACK_DEFAULT_AUDIO_TYPE,
                                    JackPortIsOutput, 0);

  if ((input_port_left == NULL) || (output_port_left == NULL) ||
      (input_port_right == NULL) || (output_port_right == NULL)) {
    fprintf(stderr, "no more JACK ports available\n");
    exit (1);
  }

  measure();
  
  if (jack_activate (client)) {
    fprintf (stderr, "cannot activate client");
    exit (1);
  }

  while (1)
    sleep(10);

  jack_client_close (client);
  
  exit (0);
}
