/*
 * PicoRadar - the app (platform independent)
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_APP_H
#define PF_APP_H

#define PF_VERSION "0.6.1"

void app_init(void);
/* one turn of the main loop: keys, network jobs, drawing */
void app_step(void);
/* a message on a plain screen (start-up, errors) */
void app_message(const char *title, const char *line1, const char *line2);

#endif
