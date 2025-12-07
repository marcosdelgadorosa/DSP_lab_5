#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "liquid/liquid.h"
#include "root_raised_cosine.h"

#include <jack/jack.h>

#define NUMCOEF RRC_TAP_NUM
#define RATE    16

// rcosdesign(0.25, 16, 16, 'normal')'

float coef[NUMCOEF];


void init_filter_coefs(void) {
    for (int n = 0; n < NUMCOEF; n++) {
        coef[n] = RRC_TAPS[n];
    }
}


//-------------------------------------------------
// symbol generator
// this will be used by all filter implementations

int nextSymbol() {
  return rand() % 2;
}

static int phase = 0;

float nextSample() {
  phase = (phase + 1) % RATE;
  if (phase == 0) {
    return (nextSymbol() ? 1.f : -1.f);
  } else {
    return 0.0f;
  }
}

//-------------------------------------------------
// Interpolating filter - Liquid design using firinterp_rrrf
// You can copy your design from the earlier part
// The only difference us that you will need TWO filters:
// one for the left channel and one for the right channel.
// Simply duplicate the code, paying attention to using the
// proper names for left and right state variables.

// liquiddsp implementation
firinterp_rrrf shaperleft;
firinterp_rrrf shaperright;

void filter_init() {

  // add a call to firinterp_rrrf_create with the proper RATE, coef, and number of filter tapes
  shaperleft  = firinterp_rrrf_create(RATE, coef, NUMCOEF);
  shaperright = firinterp_rrrf_create(RATE, coef, NUMCOEF);

}


float outputsLiquidLeft[16];
float outputsLiquidRight[16];
float shapeLiquidLeft(float sampleleft) {

   if(phase == 0) {
        firinterp_rrrf_execute(shaperleft, sampleleft, outputsLiquidLeft);
  }

  return outputsLiquidLeft[phase];

}
float shapeLiquidRight(float sampleright) {

   if(phase == 0) {
        firinterp_rrrf_execute(shaperright, sampleright, outputsLiquidRight);
  }

  return outputsLiquidRight[phase];


}

//--------------------------------------------------
// jack real-time filtering section

jack_port_t *input_port_left;
jack_port_t *output_port_left;
jack_port_t *input_port_right;
jack_port_t *output_port_right;
jack_client_t *client;

int symsync = 0;
float pulse = 0.0;

int process (jack_nframes_t nframes, void *arg) {
  jack_default_audio_sample_t *outleft, *outright, *inright;
  outleft  = jack_port_get_buffer (output_port_left, nframes);
  outright = jack_port_get_buffer (output_port_right, nframes);
  inright  = jack_port_get_buffer (input_port_right, nframes);
  for (int i=0; i<nframes; i++) {
    float sample = nextSample();
    outleft[i] = shapeLiquidLeft(sample);

    if (phase == 0) {
      symsync++;
      if (symsync == 16) {
	pulse = -1.0;
	symsync = 0;
      } else
	pulse = 0.0;
    }

    outright[i] = shapeLiquidRight(4.0 * inright[i]) + pulse;
  }
  return 0;
}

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
  filter_init();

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

  filter_init();
  
  if (jack_activate (client)) {
    fprintf (stderr, "cannot activate client");
    exit (1);
  }

  while (1)
    sleep(10);

  jack_client_close (client);
  
  exit (0);
}
