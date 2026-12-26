/* The security cameras in the app: the camera editor (name, stream address, camera account; typed on the TV with the
   keyboard, or sent from the phone), the code that opens the phone's page, and the live view, full screen, on the
   one player (core/video.h) while no film is open. Settings > Cameras lists them. */
#ifndef SB_CAMERAS_SCREEN_H
#define SB_CAMERAS_SCREEN_H
#include "core/cameras.h"
void cameras_edit(int idx); /* the editor; idx -1 a new camera */
void cameras_add_phone(void); /* the code to scan: the phone's page saves the camera to the list */
void cameras_ha_card(void); /* the code to scan: the page with the lines to paste into Home Assistant */
void cameras_view(const Camera *c); /* the live view, full screen; Back closes it */
int camview_covers(void); /* the live view is up: the page under it is not drawn */
void camview_close(void); /* the app goes away (Home pressed): the camera is let go */
int camview_live(void);
int camview_on_camvid(void); /* the viewer plays on the camera player (a film holds the main one): its sound is the camera's */
void camview_film_expand(void); /* the corner film goes full screen: the viewer closes and the camera floats in the corner again */
void camview_swap_undo(void); /* Back in a swapped viewer: the film full screen again, the camera back in the corner */ /* its picture is running: the window must be transparent */
#endif
