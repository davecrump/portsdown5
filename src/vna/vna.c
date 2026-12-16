//  Notes:

// Lime seems to have aDC compensation cicuit, s zero IF is not posible
// Lime TX frequency take about 10ms to stabilise

#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <linux/input.h>
#include <stdlib.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/types.h>
#include <linux/spi/spidev.h>
#include <math.h>
#include <wiringPi.h> // Include new WiringPi library
#include <mcp23017.h>
#include <fftw3.h>

//#include <wiringPi.h>
#include <signal.h>
#include <dirent.h>
#include <pthread.h>
#include <ctype.h>
#include <stdbool.h>
#include <lime/LimeSuite.h>

#include "vna.h"
#include "../common/font/font.h"
#include "../common/touch.h"
#include "../common/graphics.h"
#include "../common/timing.h"
#include "../common/buffer/buffer_circular.h"
#include "../common/ffunc.h"
#include "../common/hardware.h"

#define FFT_SIZE 512

pthread_t thbutton;
pthread_t thwebclick;     //  Listens for mouse clicks from web interface
pthread_t thtouchscreen;  //  listens to the touchscreen   
pthread_t thmouse;                     //  Listens to the mouse
pthread_t thPanelMonitor;              //  Reads panel switch positions
pthread_t thMeasure;                   
pthread_mutex_t text_lock;

int fd = 0;
int wscreen, hscreen;
float scaleXvalue, scaleYvalue; // Coeff ratio from Screen/TouchArea

int16_t scaled_data;

static float hanning_window_const[FFT_SIZE];
static float hamming_window_const[FFT_SIZE];

static fftwf_complex* fft_in;
static fftwf_complex* fft_out;
static fftwf_plan fft_plan;

//static float fft_data_staging[FFT_SIZE];
//static float fft_scaled_data[FFT_SIZE];
int8_t BaselineShift = 100;
float smoothing_factor = 0.99;

bool read_stream = false;
lms_stream_t tx_stream;
lms_stream_t rx_stream;

#define MAX_STATUS 6
typedef struct
{
  int x, y, w, h;                // Position, width and height of button
  status_t Status[MAX_STATUS];   // Array of text and required colour for each status
  int IndexStatus;               // The number of valid status definitions.  0 = do not display
  int NoStatus;                  // This is the active status (colour and text)
} button_t;

// Set the Colours up front
color_t Green = {.r = 0  , .g = 128, .b = 0  };
color_t Blue  = {.r = 0  , .g = 0  , .b = 128};
color_t LBlue = {.r = 64 , .g = 64 , .b = 192};
color_t DBlue = {.r = 0  , .g = 0  , .b = 64 };
color_t Grey  = {.r = 127, .g = 127, .b = 127};
color_t DGrey = {.r = 32 , .g = 32 , .b = 32 };
color_t Red   = {.r = 255, .g = 0  , .b = 0  };
color_t Black = {.r = 0  , .g = 0  , .b = 0  };

#define PATH_PCONFIG "/home/pi/portsdown/configs/portsdown_config.txt"
#define PATH_VNA_CONFIG "/home/pi/portsdown/configs/vna_config.txt"
#define PATH_SCONFIG "/home/pi/portsdown/configs/system_config.txt"
#define PATH_ICONFIG "/home/pi/portsdown/configs/sa_if_config.txt"

#define MAX_BUTTON 675
int IndexButtonInArray=0;
button_t ButtonArray[MAX_BUTTON];
int CurrentMenu = 1;
int CallingMenu = 1;
char KeyboardReturn[64];

int Inversed = 0;
int  scaledX, scaledY;
char DisplayType[31] = "Element14_7";
int wbuttonsize = 100;
int hbuttonsize = 50;
int rawX, rawY;
int i;
bool freeze = false;
bool frozen = false;
bool normalised = false;
bool normalising = false;
bool normalise_requested = false;
bool activescan = false;
bool finishednormalising = false;
int y[501];                 // Actual displayed values on the chart
int norm[501];              // Normalisation corrections
int scaledadresult[501];    // Sensed power Result
int normleveloffset = 300;  
int previous_phase;         // Identifies whether phase has shifted 90 deg
int phase_offset;           // Correct for 90 deg phase shifts
float loopback_phase;         // sensed phase during loopback
bool new_sweep = false;      // set at the start of a sweep
float display_i;
float display_q;
int previous_smith_x[500];
int smith_x[500];
int previous_smith_y[500];
int smith_y[500];
float norm_factor[500];
float norm_angle[500];
bool iqvalid = false;
bool first_smith = false;   // set to true to disable erase on first paint of Smith chart
int scaled_phase;         // degrees scaled 21 to + 380

int startfreq = 0;
int stopfreq = 0;
int centrefreq = 437000; // kHz
int freqspan = 50000;    // kHz
int points = 500;
int stride = 1;
int normlevel = -20;
int normlabel = 0;
char PlotTitle[63] = "-";
bool ContScan = false;
bool ModeChanged = true;
bool PortsdownExitRequested = false;
bool app_exit = false;
char Mode[63] = "gain";                // gain, phase, smith

char DisplayType[31];                  // Element14_7, touch2, hdmi, web
int VLCTransform = 0;                  // 0, 90, 180 or 270
int FBOrientation = 0;                 // 0, 90, 180 or 270
int HDMIResolution = 720;              // HDMI Resolution 720/1080
bool KeyLimePiEnabled = true;          // false for release

uint8_t samode = 1;                      // Mode selected on front panel
bool automode = true;                    // set to false to force a mode (persistent)
int32_t atten = 0;                       // Input attenuator, 0 through -80 dB
bool samodeauto = true;                  // enables front panel control of which running app
bool LimeStarted = false;                // delays checking mode until Lime is started so that it can shut down cleanly

int markerx = 250;
int markery = 15;
int smithmarkerx;
int smithmarkery;
int previoussmithmarkerx;
int previoussmithmarkery;

bool markeron = false;
int markermode = 7;       // 2 peak, 3, null, 4 man, 7 off
int historycount = 0;
int markerxhistory[10];
int markeryhistory[10];
int manualmarkerx = 250;

int tracecount = 0;  // Used for speed testing
int exit_code;

char Source[63];     // lime

// Lime Control
bool LimeCalibrated = false;
bool LimeCalRequired = true;
bool LimeOPOnRequested = false;
bool LimeOPOn = false;
bool LimeRun = false;
bool DoLimeCal = false;
int64_t LimeCalFreq;
int LimeGain = 70;
int LimeRXGain = 30;

// Pluto Control
int PlutoPwr = 10;
int PlutoRXGain = 10;
bool PlutoCalibrated = false;
bool PlutoCalRequired = true;
bool PlutoOPOnRequested = false;
bool PlutoOPOn = false;
bool DoPlutoCal = false;
bool PlutoRun = false;
pthread_t thplutostream;        //


//Lime SDR Device structure, should be initialized to NULL
static lms_device_t* device = NULL;
pthread_t thlimestream;        //
lime_fft_buffer_t lime_fft_buffer;

bool webcontrol = false;   // Enables webcontrol on a Portsdown 4
bool webclicklistenerrunning = false; // Used to only start thread if required
char WebClickForAction[7] = "no";  // no/yes
char ProgramName[255];             // used to pass prog name char string to listener
int *web_x_ptr;                // pointer
int *web_y_ptr;                // pointer
int web_x;                     // click x 0 - 799 from left
int web_y;                     // click y 0 - 480 from top
int TouchX;
int TouchY;
int TouchPressure;
int TouchTrigger = 0;
bool touchneedsinitialisation = true;
bool touch_inverted = false;
bool FalseTouch = false;     // used to simulate a screen touch if a monitored event finishes

bool mouse_active = false;             // set true after first movement of mouse
bool MouseClickForAction = false;      // set true on left click of mouse
int mouse_x;                           // click x 0 - 799 from left
int mouse_y;                           // click y 0 - 479 from bottom
bool image_complete = true;            // prevents mouse image buffer from being copied until image is complete
bool mouse_connected = false;          // Set true if mouse detected at startup

char DisplayType[31];
bool rotate_display = true;
bool touchscreen_present = false;

//////////////////////////////////////////// FUNCTION PROTOTYPES ////////////////////////////

void GetConfigParam(char *PathConfigFile, char *Param, char *Value);
void SetConfigParam(char *PathConfigFile, char *Param, char *Value);
void CheckConfigFile();
void ReadSavedParams();
void *WaitTouchscreenEvent(void * arg);
void *WaitMouseEvent(void * arg);
void *WebClickListener(void * arg);
void parseClickQuerystring(char *query_string, int *x_ptr, int *y_ptr);
FFUNC touchscreenClick(ffunc_session_t * session);
void initSource();
void CalibrateSource();
void setOutput(int64_t TestFreq);
void *LimeStream(void * arg);
void LimeOff();
void *PlutoStream(void * arg);
void PlutoOff();
void take_snap();
void snap_from_menu();
void do_snapcheck();
int IsImageToBeChanged(int x,int y);
int CheckMouse();
void Keyboard(char RequestText[63], char InitText[63], int MaxLength);
int openTouchScreen(int NoDevice);
int getTouchScreenDetails(int *screenXmin, int *screenXmax,int *screenYmin,int *screenYmax);
void TransformTouchMap(int x, int y);
int IsButtonPushed(int NbButton, int x, int y);
int IsMenuButtonPushed(int x, int y);
int InitialiseButtons();
int AddButton(int x, int y, int w, int h);
int ButtonNumber(int MenuIndex, int Button);
int CreateButton(int MenuIndex, int ButtonPosition);
int AddButtonStatus(int ButtonIndex, char *Text, color_t *Color);
void AmendButtonStatus(int ButtonIndex, int ButtonStatusIndex, char *Text, color_t *Color);
void DrawButton(int ButtonIndex);
void SetButtonStatus(int ButtonIndex, int Status);
int GetButtonStatus(int ButtonIndex);
int getTouchSampleThread(int *rawX, int *rawY, int *rawPressure);
int getTouchSample(int *rawX, int *rawY, int *rawPressure);
void UpdateWindow();
void wait_touch();
//void MsgBox4(char *message1, char *message2, char *message3, char *message4);
void CalculateMarkers();
void Normalise();
void SetFreq(int button);
void SetSpan(int button);
void SetPoints(int button);
void SetMode(int button);
void SetTitle();
void SetNormLevel(int button);
void SetLimeGain();
void SetLimeRXGain();
void SetPlutoPwr();
void ChangeSensor(int button);
void *WaitButtonEvent(void * arg);
void Define_Menu1();                 // Main Menu
void Start_Highlights_Menu1();
void Define_Menu2();                 // Marker Menu
void Start_Highlights_Menu2();
void Define_Menu3();
void Define_Menu4();                 // System Menu
void Define_Menu5();
void Start_Highlights_Menu5();
void Define_Menu6();                 // Centre Freq Menu
void Start_Highlights_Menu6();
void Define_Menu7();                 // VNA Scan Width Menu
void Start_Highlights_Menu7();
void Define_Menu8();                 // VNA plot points menu
void Start_Highlights_Menu8();
void Define_Menu9();                 // VNA Sensor Menu
void Start_Highlights_Menu9();
void Define_Menu10();                // Config Menu
void Define_Menu11();                // Source Level Menu
void Define_Menu12();                // Input gain Menu
void Define_Menu13();                // Mode Menu
void Start_Highlights_Menu13();

void Define_Menu41();
void DrawEmptyScreen();
void DrawYaxisLabels();
void DrawSettings();
void DrawTrace(int xoffset, int prev2, int prev1, int current);
void DrawMarkerX(uint8_t r, uint8_t g, uint8_t b);
void DrawCircle(int xoffset, int yoffset, int radius, uint8_t r, uint8_t g, uint8_t b);
int limit_y(int y_value);
void main_fft_init(void);
static void fft_fftw_close(void);
void *Measure_thread(void *arg);
void *PanelMonitor_thread(void *arg);
static void cleanexit(int calling_exit_code);
static void terminate(int dummy);

///////////////////////////////////////////// DATA HANDLING UTILITIES ////////////////////////

/***************************************************************************//**
 * @brief Looks up the value of a Param in PathConfigFile and sets value
 *        Used to look up the configuration from portsdown_config.txt
 *
 * @param PatchConfigFile (str) the name of the configuration text file
 * @param Param the string labeling the parameter
 * @param Value the looked-up value of the parameter
 *
 * @return void
*******************************************************************************/

void GetConfigParam(char *PathConfigFile, char *Param, char *Value)
{
  char * line = NULL;
  size_t len = 0;
  int read;
  char ParamWithEquals[255];
  strcpy(ParamWithEquals, Param);
  strcat(ParamWithEquals, "=");

  //printf("Get Config reads %s for %s ", PathConfigFile , Param);

  FILE *fp=fopen(PathConfigFile, "r");
  if(fp != 0)
  {
    while ((read = getline(&line, &len, fp)) != -1)
    {
      if(strncmp (line, ParamWithEquals, strlen(Param) + 1) == 0)
      {
        strcpy(Value, line+strlen(Param)+1);
        char *p;
        if((p=strchr(Value,'\n')) !=0 ) *p=0; //Remove \n
        break;
      }
    }
  }
  else
  {
    printf("Config file not found \n");
  }
  fclose(fp);
}


/***************************************************************************//**
 * @brief sets the value of Param in PathConfigFile from a program variable
 *        Used to store the configuration in portsdown_config.txt
 *
 * @param PatchConfigFile (str) the name of the configuration text file
 * @param Param the string labeling the parameter
 * @param Value the looked-up value of the parameter
 *
 * @return void
*******************************************************************************/

void SetConfigParam(char *PathConfigFile, char *Param, char *Value)
{
  char * line = NULL;
  size_t len = 0;
  int read;
  char Command[511];
  char BackupConfigName[240];
  strcpy(BackupConfigName,PathConfigFile);
  strcat(BackupConfigName,".bak");
  FILE *fp=fopen(PathConfigFile,"r");
  FILE *fw=fopen(BackupConfigName,"w+");
  char ParamWithEquals[255];
  strcpy(ParamWithEquals, Param);
  strcat(ParamWithEquals, "=");

  if(fp!=0)
  {
    while ((read = getline(&line, &len, fp)) != -1)
    {
      if(strncmp (line, ParamWithEquals, strlen(Param) + 1) == 0)
      {
        fprintf(fw, "%s=%s\n", Param, Value);
      }
      else
      {
        fprintf(fw, line);
      }
    }
    fclose(fp);
    fclose(fw);
    snprintf(Command, 511, "cp %s %s", BackupConfigName, PathConfigFile);
    system(Command);
  }
  else
  {
    printf("Config file not found \n");
    fclose(fp);
    fclose(fw);
  }
}


void CheckConfigFile()
{
//  char shell_command[255];
//  FILE *fp;
//  int r;

//  sprintf(shell_command, "grep -q 'plutopwr=' %s", PATH_VNA_CONFIG);
//  fp = popen(shell_command, "r");
//  r = pclose(fp);
//  if (WEXITSTATUS(r) != 0)
//  {
//    printf("Updating Config File\n");
//    sprintf(shell_command, "echo plutopwr=10 >> %s", PATH_VNA_CONFIG);
//    system(shell_command); 
//  } 
}


void ReadSavedParams()
{
  char response[63] = "0";

  GetConfigParam(PATH_VNA_CONFIG, "centrefreq", response);
  centrefreq = atoi(response); // in kHz

  strcpy(response, "0");
  GetConfigParam(PATH_VNA_CONFIG, "freqspan", response);
  freqspan = atoi(response);

  startfreq = centrefreq + freqspan / 2;
  stopfreq = centrefreq - freqspan / 2;  // All in kHz

  strcpy(response, "0");
  GetConfigParam(PATH_VNA_CONFIG, "points", response);
  points = atoi(response);
  if (points == 0)
  {
    points = 500;
    printf ("Error: Points read from config file as 0.\n");
  }
  stride = 500 / points;

  strcpy(response, "-20");  // this is the default level
  GetConfigParam(PATH_VNA_CONFIG, "normlevel", response);
  normlevel = atoi(response);

  strcpy(response, "0");  // this is the default label
  GetConfigParam(PATH_VNA_CONFIG, "normlabel", response);
  normlabel = atoi(response);

  strcpy(PlotTitle, "-");  // this is the "do not display" response
  GetConfigParam(PATH_VNA_CONFIG, "title", PlotTitle);

  strcpy(Source, "-");  // like lime
  GetConfigParam(PATH_VNA_CONFIG, "source", Source);

  strcpy(response, "70");  // this is the default level
  GetConfigParam(PATH_VNA_CONFIG, "limegain", response);
  LimeGain = atoi(response);

  strcpy(response, "25");  // this is the default level
  GetConfigParam(PATH_VNA_CONFIG, "limerxgain", response);
  LimeRXGain = atoi(response);

  strcpy(response, "10");  // this is the default level
  GetConfigParam(PATH_VNA_CONFIG, "plutopwr", response);
  PlutoPwr = atoi(response);

  strcpy(response, "10");  // this is the default level
  GetConfigParam(PATH_VNA_CONFIG, "plutorxgain", response);
  PlutoRXGain = atoi(response);

  strcpy(response, "gain");  // this is the default mode
  GetConfigParam(PATH_VNA_CONFIG, "mode", Mode);

  strcpy(response, "0");  // highlight null responses
  GetConfigParam(PATH_SCONFIG, "display", response);
  strcpy (DisplayType, response);

  strcpy(response, "0");  // highlight null responses
  GetConfigParam(PATH_SCONFIG, "vlctransform", response);
  VLCTransform = atoi(response);

  strcpy(response, "0");  // highlight null responses
  GetConfigParam(PATH_SCONFIG, "fborientation", response);
  FBOrientation = atoi(response);

  strcpy(response, "0");  // highlight null responses
  GetConfigParam(PATH_SCONFIG, "hdmiresolution", response);
  HDMIResolution = atoi(response);

  strcpy(response, "0");  // highlight null responses
  GetConfigParam(PATH_SCONFIG, "touch", response);
  if (strcmp(response, "normal") == 0)
  {
    touch_inverted = false;
  }
  else
  {
    touch_inverted = true;
  }

  GetConfigParam(PATH_SCONFIG, "webcontrol", response);
  if (strcmp(response, "enabled") == 0)
  {
    webcontrol = true;
    pthread_create (&thwebclick, NULL, &WebClickListener, NULL);
    webclicklistenerrunning = true;
  }
  else
  {
    webcontrol = false;
    system("cp /home/pi/portsdown/images/web_not_enabled.png /home/pi/tmp/screen.png");
  }

  strcpy(response, "disabled");  // Default response
  GetConfigParam(PATH_SCONFIG, "keylimepi", response);
  HDMIResolution = atoi(response);
  if (strcmp(response, "enabled") == 0)
  {
    KeyLimePiEnabled = true;
  }
  else
  {
    KeyLimePiEnabled = false;
  }

  strcpy(response, "manual");
  GetConfigParam(PATH_ICONFIG, "samodesel", response);
  if (strcmp(response, "auto") == 0)
  {
    samodeauto = true;
  }
  else
  {
    samodeauto = false;
  }
}


void *WaitTouchscreenEvent(void * arg)
{
  int TouchTriggerTemp;
  int rawX;
  int rawY;
  int rawPressure;
  while (true)
  {
    TouchTriggerTemp = getTouchSampleThread(&rawX, &rawY, &rawPressure);
    TouchX = rawX;
    TouchY = rawY;
    TouchPressure = rawPressure;
    TouchTrigger = TouchTriggerTemp;
  }
  return NULL;
}


void *WaitMouseEvent(void * arg)
{
  int x = 0;
  int y = 0;
  int scroll = 0;
  int fd;
  //t inv_y;

  bool left_button_action = false;

  // Note x = y = 0 at bottom left

  if ((fd = open("/dev/input/event0", O_RDONLY)) < 0)
  {
    perror("evdev open");
    exit(1);
  }
  struct input_event ev;

  while(1)
  {
    read(fd, &ev, sizeof(struct input_event));

    if (ev.type == 2)  // EV_REL
    {
      if (ev.code == 0) // x
      {
        x = x + ev.value;
        if (x < 0)
        {
          x = 0;
        }
        if (x > 799)
        {
          x = 799;
        }
        //printf("value %d, type %d, code %d, x_pos %d, y_pos %d\n",ev.value,ev.type,ev.code, x, y);
        //printf("x_pos %d, y_pos %d\n", x, y);
        mouse_active = true;
        moveCursor(x, y);
        mouse_x = x;
        mouse_y = y;
      }
      else if (ev.code == 1) // y
      {
        y = y - ev.value;
        if (y < 0)
        {
          y = 0;
        }
        if (y > 479)
        {
          y = 479;
        }
        //printf("value %d, type %d, code %d, x_pos %d, y_pos %d\n",ev.value,ev.type,ev.code, x, y);
        //printf("x_pos %d, y_pos %d\n", x, y);
        mouse_active = true;
        while (image_complete == false)  // Wait for menu to be drawn
        {
          usleep(1000);
        }
        mouse_active = true;
        moveCursor(x, y);
        mouse_x = x;
        mouse_y = y;
      }
      else if (ev.code == 8) // scroll wheel
      {
        scroll = scroll + ev.value;
        //printf("value %d, type %d, code %d, scroll %d\n",ev.value,ev.type,ev.code, scroll);
      }
      else
      {
        //printf("value %d, type %d, code %d\n", ev.value, ev.type, ev.code);
      }
    }

    else if (ev.type == 4)  // EV_MSC
    {
      if (ev.code == 4) // ?
      {
        if (ev.value == 589825)
        { 
          //printf("value %d, type %d, code %d, left mouse click \n", ev.value, ev.type, ev.code);
          //printf("Waiting for up or down signal\n");
          left_button_action = true;
        }
        if (ev.value == 589826)
        { 
          printf("value %d, type %d, code %d, right mouse click \n", ev.value, ev.type, ev.code);
        }
      }
    }
    else if (ev.type == 1)
    {
      //printf("value %d, type %d, code %d\n", ev.value, ev.type, ev.code);

      if ((left_button_action == true) && (ev.code == 272) && (ev.value == 1) && (mouse_active == true))
      {
        mouse_x = x;
        mouse_y = y;
        MouseClickForAction = true;
      }
      left_button_action = false;
    }
    else
    { 
      //printf("value %d, type %d, code %d\n", ev.value, ev.type, ev.code);
    }
    //printf("Mouse X = %d, mouse Y = %d\n", x, y);
  }
}


void *WebClickListener(void * arg)
{
  while (webcontrol)
  {
    //(void)argc;
	//return ffunc_run(ProgramName);
	ffunc_run(ProgramName);
  }
  webclicklistenerrunning = false;
  return NULL;
}


void parseClickQuerystring(char *query_string, int *x_ptr, int *y_ptr)
{
  char *query_ptr = strdup(query_string),
  *tokens = query_ptr,
  *p = query_ptr;

  while ((p = strsep (&tokens, "&\n")))
  {
    char *var = strtok (p, "="),
         *val = NULL;
    if (var && (val = strtok (NULL, "=")))
    {
      if(strcmp("x", var) == 0)
      {
        *x_ptr = atoi(val);
      }
      else if(strcmp("y", var) == 0)
      {
        *y_ptr = atoi(val);
      }
    }
  }
}


FFUNC touchscreenClick(ffunc_session_t * session)
{
  ffunc_str_t payload;

  if( (webcontrol == false) || ffunc_read_body(session, &payload) )
  {
    if( webcontrol == false)
    {
      return;
    }

    ffunc_write_out(session, "Status: 200 OK\r\n");
    ffunc_write_out(session, "Content-Type: text/plain\r\n\r\n");
    ffunc_write_out(session, "%s\n", "click received.");
    fprintf(stderr, "Received click POST: %s (%ld)\n", payload.data?payload.data:"", payload.len);

    int x = -1;
    int y = -1;
    parseClickQuerystring(payload.data, &x, &y);
    printf("After Parse: x: %d, y: %d\n", x, y);

    if((x >= 0) && (y >= 0))
    {
      web_x = x;                 // web_x is a global int
      web_y = y;                 // web_y is a global int
      strcpy(WebClickForAction, "yes");
      printf("Web Click Event x: %d, y: %d\n", web_x, web_y);
    }
  }
  else
  {
    ffunc_write_out(session, "Status: 400 Bad Request\r\n");
    ffunc_write_out(session, "Content-Type: text/plain\r\n\r\n");
    ffunc_write_out(session, "%s\n", "payload not found.");
  }
}


void initSource()
{
  if(strcmp(Source, "lime") == 0)
  {
    LimeRun = true;
    pthread_create (&thlimestream, NULL, &LimeStream, NULL);
  }
  if(strcmp(Source, "pluto") == 0)
  {
    PlutoRun = true;
    pthread_create (&thplutostream, NULL, &LimeStream, NULL);
  }
}


void CalibrateSource()
{
  if(strcmp(Source, "lime") == 0)
  {
    DoLimeCal = true;

    // Wait for cal to finish before scanning again
    while (DoLimeCal == true)
    {
      usleep(1000);
      freeze = true;
    }
    freeze = false;
  }
}

void printBinary(uint16_t num)
{
  for (int i = sizeof(uint16_t) * 8 - 1; i >= 0; i--)
  {
    printf("%d", (num >> i) & 1);
  }
  printf("\n");
}


void setOutput(int64_t TestFreq)
{
  //TestFreq = 437000000;
//printf("Start Gain set\n");
  TestFreq = TestFreq - 1000000;
  if(strcmp(Source, "lime") == 0)
  {
    // Check bounds
    if (TestFreq > 3500000000)
    {
      TestFreq = 3500000000;
    }
    if (TestFreq < 25000000)
    {
      TestFreq = 25000000;
    }

    if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, (float)LimeGain * 0.01) != 0)
    {
      printf("Error - unable to set Lime Gain\n");
    }

//printf("Start Frequency set\n");

    // Set the TX center frequency
    if (LMS_SetLOFrequency(device, LMS_CH_TX, 0, (double)(TestFreq)) != 0)

    {
      printf("Error - unable to set Lime TX Frequency %ld in setOutput\n", TestFreq);
    }

    // Set the RX center frequency
    if (LMS_SetLOFrequency(device, LMS_CH_RX, 0, (double)(TestFreq)) != 0)
    {
      printf("Error - unable to set Lime RX Frequency %ld in setOutput\n", TestFreq);
    }

//printf("frequencies set\n");
 
    read_stream = true;   // Signal that the frequency change is complete
  }
}


void *LimeStream(void * arg)
{
  const double frequency = (double)(1000 * centrefreq);  //  frequency is in Hz, centrefreq is in kHz
  const double sample_rate = 8e6;    // sample rate to 8 MHz
  const double tone_freq = 1e6;      // tone frequency 1 MHz
  const double f_ratio = tone_freq/sample_rate;

  //CheckLimeReady();

  //Find devices
  int n;
  lms_info_str_t list[8]; //should be large enough to hold all detected devices
  if ((n = LMS_GetDeviceList(list)) < 0) //NULL can be passed to only get number of devices
  {
    printf("Error - unable to find Lime Device\n");
  }

  //open the first device
  if (LMS_Open(&device, list[0], NULL))
  {
    printf("Error - unable to open first Lime Device\n");
  }

  //Initialize device with default configuration
  if (LMS_Init(device)!=0)
  {
    printf("Error - unable to initialise Lime Device\n");
  }

  // Enable TX channel,Channels are numbered starting at 0
  if (LMS_EnableChannel(device, LMS_CH_TX, 0, true) != 0)
  {
    printf("Error - unable to enable TX Channel\n");
  }

  // Enable the RX channel
  if (LMS_EnableChannel(device, LMS_CH_RX, 0, true) != 0)
  {
    printf("Error - unable to enable RX Channel\n");
  }

  // Set sample rate
  if (LMS_SetSampleRate(device, sample_rate, 8) != 0)
  {
    printf("Error - unable to set Lime sample rate\n");
  }

  double sr_host, sr_rf;
  if (LMS_GetSampleRate(device, LMS_CH_RX, 0, &sr_host, &sr_rf) < 0)
  {
    fprintf(stderr, "Warning : LMS_GetSampleRate() : %s\n", LMS_GetLastErrorMessage());
    return NULL;
  }
  printf("Lime RX Samplerate: Host: %.1fKs, RF: %.1fKs\n", (sr_host/1000.0), (sr_rf/1000.0));

  // Set inital TX center frequency
  if (LMS_SetLOFrequency(device, LMS_CH_TX, 0, frequency) != 0)
  {
    printf("Error - unable to set Lime TX Frequency in LimeStream\n");
  }

  // Set inital RX center frequency
  if (LMS_SetLOFrequency(device, LMS_CH_RX, 0, frequency) != 0)
  {
    printf("Error - unable to set Lime RX Frequency in LimeStream\n");
  }

  // set TX gain for calibration
  if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, 0.5) != 0)
  {
    printf("Error - unable to set Lime Gain\n");
  }

  // calibrate Tx, continue on failure
  if (LMS_Calibrate(device, LMS_CH_TX, 0, sample_rate, 0) != 0)
  {
    printf("Error - unable to Calibrate TX on first attempt\n");
  }
  LimeCalibrated = true;
  LimeCalRequired = false;

  if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, 0.01) != 0)  // set gain to low lwevel
  {
    printf("Error - unable to set Lime TX Gain\n");
  }
    
  // Set the RX gain
  if (LMS_SetNormalizedGain(device, LMS_CH_RX, 0, (float)LimeRXGain * 0.01) != 0)  // gain is 0  to 1.0
  {
    printf("Error - unable to set Lime RX Gain\n");
  }

  // Perform the initial RX calibration
  if (LMS_Calibrate(device, LMS_CH_RX, 0, 5000000, 0) < 0)
  {
    printf("Error - unable to Calibrate RX on first attempt\n");
  }
  LimeCalFreq = frequency / 1000; // in kHz

  // TX Streaming Setup lms_stream_t tx_stream is set globally
  tx_stream.channel = 0;                   // channel number
  tx_stream.fifoSize = 256*1024;           // fifo size in samples
  tx_stream.throughputVsLatency = 0.5;     // 0 min latency, 1 max throughput
  tx_stream.dataFmt = LMS_FMT_F32;         // floating point samples
  tx_stream.isTx = true;                   // TX channel
  LMS_SetupStream(device, &tx_stream);

  // Initialize TX data buffers
  const int buffer_size = 1024*8;
  float tx_buffer[2*buffer_size];          // buffer to hold complex values (2*samples))
  int i;

  float tone_amplitude = 0.3;  //   scale 0 - 1.0

  for (i = 0; i <buffer_size; i++)         // generate TX tone
  {
    const double pi = acos(-1);
    double w = 2 * pi * i * f_ratio;
    tx_buffer[2 * i    ] = tone_amplitude * cos(w);
    tx_buffer[2 * i + 1] = tone_amplitude * sin(w);
    //tx_buffer[2*i] = 0.3;
    //tx_buffer[2*i+1] = 0.0;
  }  

  float null_buffer[2 * buffer_size];
  for (i = 0; i < (2 * buffer_size); i++)       // Initialise null array
  {
   null_buffer[i] = 0.0;
  }

  // Set the RX Analog LPF bandwidth (minimum of device is 1.4 MHz)
  if (LMS_SetLPFBW(device, LMS_CH_RX, 0, (14000000)) != 0)
  {
    printf("Failed to set RX analog bandwidth\n");
  }

  // Disable test signals generation in RX channel
  if (LMS_SetTestSignal(device, LMS_CH_RX, 0, LMS_TESTSIG_NONE, 0, 0) != 0)
  {
    printf("Failed to disable test signal\n");
  }

  // RX Streaming Setup
  //lms_stream_t rx_stream;

  // Initialize RX streams
  rx_stream.channel = 0;                 //channel number
  rx_stream.fifoSize = 1024 * 1024;      //fifo size in samples
  rx_stream.throughputVsLatency = 0.5;
  rx_stream.isTx = false; //RX channel
  rx_stream.dataFmt = LMS_FMT_F32;

  // Set up RX steaming metadata
  lms_stream_meta_t rx_metadata;            // Use metadata for additional control over sample receive function behavior
  rx_metadata.flushPartialPacket = false;   // currently has no effect in RX?
  rx_metadata.waitForTimestamp = false;     // currently has no effect in RX?

  if (LMS_SetupStream(device, &rx_stream) != 0)
  {
    printf("Failed to set-up RX stream\n");
  }

  // Initialize RX data buffers
  const int rxbuffersize = 8 * 1024; // 8192 I+Q samples
  float *rxbuffer;
  rxbuffer = malloc(rxbuffersize * 2 * sizeof(float)); //buffer to hold complex values (2*samples))

  const int send_cnt = (int)(buffer_size*f_ratio) / f_ratio;
  int samplesRead = 0;

  // Start TX stream
  if (LMS_StartStream(&tx_stream) != 0)
  {
    printf("Failed to start TX streaming\n");
  }

  // Start RX stream
  if (LMS_StartStream(&rx_stream) != 0)
  {
    printf("Failed to start RX streaming\n");
  }

  // Main Lime streaming and control loop runs continuously 
  while (LimeRun) 
  {
    int ret;

    // Handle Lime on or off, or gain change 
    if (LimeOPOnRequested != LimeOPOn)
    {
      if (LimeOPOnRequested)             // Set the Lime Gain to the requested Level
      {
        if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, (float)LimeGain * 0.01) != 0)
        {
          printf("Error - unable to set Lime Gain\n");
        }
        if (LMS_SetNormalizedGain(device, LMS_CH_RX, 0, (float)LimeRXGain * 0.01) != 0)
        {
          printf("Error - unable to set Lime Gain\n");
        }
        LimeOPOn = true;
      }
      else
      {
        if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, 0.01) != 0)
        {
          printf("Error - unable to set Lime Gain\n");
        }
        LimeOPOn = false;
      }
    }

    // Handle Lime Calibration
    if (DoLimeCal)
    {
      if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, 0.7) != 0)  // set gain to enable cal
      {
        printf("Error - unable to set Lime Gain\n");
      }

      // Calibrate
      if (LMS_Calibrate(device, LMS_CH_TX, 0, sample_rate, 0) != 0)  // 
      {
        printf("Error - unable to Calibrate in LimeRun\n");
      }
      // Calibrate
      if (LMS_Calibrate(device, LMS_CH_RX, 0, sample_rate, 0) != 0)  // 
      {
        printf("Error - unable to Calibrate in LimeRun\n");
      }

      if (LimeOPOn)                                              // If output is on
      {
        if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, (float)LimeGain * 0.01) != 0)  // set gain to output level
        {
          printf("Error - unable to set Lime Gain\n");
        }
      }
      else 
      {
        if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, 0.01) != 0)  // set gain to low level
        {
          printf("Error - unable to set Lime Gain\n");
        }
      }

      // Restart the streams after calibration (Clears some very odd issues)
      if (LMS_StartStream(&tx_stream) != 0)
      {
        printf("Failed to start TX streaming\n");
      }

      // Start RX stream
      if (LMS_StartStream(&rx_stream) != 0)
      {
        printf("Failed to start RX streaming\n");
      }

      // Reset triggers
      DoLimeCal = false;
      LimeCalibrated = true;
      LimeCalRequired = false;
      LimeCalFreq = centrefreq;     // in kHz
    }


    // Send the TX stream
    if (LimeOPOn)
    {
      //Transmit USB samples
      ret = LMS_SendStream(&tx_stream, tx_buffer, send_cnt, NULL, 1000);
    }
    else
    {
      //Transmit null samples
      ret = LMS_SendStream(&tx_stream, null_buffer, send_cnt, NULL, 1000);
    }
   
    if (ret != send_cnt)
    {
      printf("error: samples sent: error: %d samples sent\n", ret);
    }

    // Read Receive Stream
    samplesRead = LMS_RecvStream(&rx_stream, rxbuffer, rxbuffersize, &rx_metadata, 1000);

    // Copy out the (fft) buffer for Analysis

    // Lock the fft buffer
    pthread_mutex_lock(&lime_fft_buffer.mutex);

    // Reset index so FFT knows it's new data
    lime_fft_buffer.index = 0;
    memcpy(lime_fft_buffer.data, rxbuffer, (samplesRead * 2 * sizeof(float)));
    lime_fft_buffer.size = (samplesRead * sizeof(float));

    // Signal that buffer is ready and unlock buffer
    pthread_cond_signal(&lime_fft_buffer.signal);
    pthread_mutex_unlock(&lime_fft_buffer.mutex);

  } // End of the streaming loop

  // LimeRun is false, so stop the stream
  printf("Stopping stream and closing Lime\n");

  // Stop Stream
  //if (LMS_StopStream(&tx_stream) != 0)  
  //{
  //  printf("Error - unable to set stop stream\n");
  //}
  //printf("Stream Stopped\n");

  // Destroy Stream
  //if (LMS_DestroyStream(device, &tx_stream) != 0) 
  //{
  //  printf("Error - unable to set destroy stream\n");
  //}
  //printf("Stream Destroyed\n");

  //Disable TX channel
  //if (LMS_EnableChannel(device, LMS_CH_TX, 0, false) != 0)
  //{
  //  printf("Error - unable to Disable Lime TX Channel\n");
  //}
  //printf("TX Channel Disabled\n");

  // Close device
  if (LMS_Close(device) == 0)
  {
    printf("LimeSDR Device Closed\n");
  }
  
  printf("Lime shutdown complete\n");

  LimeOPOn = false;
  return NULL;
}


void LimeOff()
{
  if (LimeRun)
  {
    LimeRun = false;
usleep(100000);
    //pthread_join(thlimestream, NULL);
  }

  system("/home/pi/portsdown/bin/limesdr_stopchannel");
}


void *PlutoStream(void * arg)
{
  return NULL;
}


void PlutoOff()
{
  if (PlutoRun)
  {
    PlutoRun = false;
    pthread_join(thplutostream, NULL);
  }

  //system("/home/pi/rpidatv/bin/limesdr_stopchannel");
}


void take_snap()
{
  FILE *fp;
  char SnapIndex[255];
  int SnapNumber;
  char mvcmd[255];
  char echocmd[255];
  char SnapIndexText[255];

  // Fetch the Next Snap serial number
  fp = popen("cat /home/pi/snaps/snap_index.txt", "r");
  if (fp == NULL) 
  {
    printf("Failed to run command\n" );
    exit(1);
  }
  // Read the output a line at a time - output it. 
  while (fgets(SnapIndex, 20, fp) != NULL)
  {
    //printf("%s", SnapIndex);
  }

  pclose(fp);

  SnapNumber=atoi(SnapIndex);  // this is the next snap number to be saved.  Needs incrementing before exit

  fb2png(); // saves snap to /home/pi/tmp/snapshot.png

  system("convert /home/pi/tmp/snapshot.png /home/pi/tmp/screen.jpg");

  sprintf(SnapIndexText, "%d", SnapNumber);
  strcpy(mvcmd, "cp /home/pi/tmp/screen.jpg /home/pi/snaps/snap");
  strcat(mvcmd, SnapIndexText);
  strcat(mvcmd, ".jpg >/dev/null 2>/dev/null");
  system(mvcmd);

  snprintf(echocmd, 50, "echo %d > /home/pi/snaps/snap_index.txt", SnapNumber + 1);
  system (echocmd); 
}


void snap_from_menu()
{
  freeze = true; 
  SetButtonStatus(ButtonNumber(CurrentMenu, 0), 1);  // hide the capture button 
  UpdateWindow();                                    // paint the hide

  while(! frozen)                                    // wait till the end of the scan
  {
    usleep(10);
  }
system("ls -l /home/pi/tmp/");

  take_snap();
system("ls -l /home/pi/tmp/");

  SetButtonStatus(ButtonNumber(CurrentMenu, 0), 0);  // unhide the button
  UpdateWindow();                                    // paint the un-hide
  freeze = false;
}


void do_snapcheck()
{
  FILE *fp;
  char SnapIndex[255];
  int SnapNumber;
  int Snap;
  int LastDisplayedSnap = -1;
  int rawX, rawY, rawPressure;
  int TCDisplay = -1;

  char fbicmd[255];
  char rotatecmd[255];
  char labelcmd[255];

  // Fetch the Next Snap serial number
  fp = popen("cat /home/pi/snaps/snap_index.txt", "r");
  if (fp == NULL) 
  {
    printf("Failed to run command\n" );
    exit(1);
  }
  // Read the output a line at a time - output it. 
  while (fgets(SnapIndex, 20, fp) != NULL)
  {
    printf("%s", SnapIndex);
  }

  pclose(fp);

  SnapNumber=atoi(SnapIndex);
  Snap = SnapNumber - 1;

  while (((TCDisplay == 1) || (TCDisplay == -1)) && (SnapNumber != 0))
  {
    if(LastDisplayedSnap != Snap)  // only redraw if not already there
    {
      sprintf(SnapIndex, "%d", Snap);

      if (FBOrientation == 180)
      {
        system("rm /home/pi/tmp/snapinverted.jpg >/dev/null 2>/dev/null");
        system("rm /home/pi/tmp/labelledsnap.jpg >/dev/null 2>/dev/null");

        // Label the snap before inverting it
        strcpy(labelcmd, "convert /home/pi/snaps/snap");
        strcat(labelcmd, SnapIndex);
        strcat(labelcmd, ".jpg -pointsize 20 -fill white -draw 'text 5,460 \"Snap ");
        strcat(labelcmd, SnapIndex);
        strcat(labelcmd, "\"' /home/pi/tmp/labelledsnap.jpg");
        system(labelcmd);

        // Invert the labelled snap
        strcpy(rotatecmd, "convert /home/pi/tmp/labelledsnap");
        strcat(rotatecmd, ".jpg -rotate 180 /home/pi/tmp/snapinverted.jpg");
        system(rotatecmd);

        // Display it
        strcpy(fbicmd, "sudo fbi -T 1 -noverbose -a /home/pi/tmp/snapinverted.jpg >/dev/null 2>/dev/null");
        system(fbicmd);
      }
      else
      {
        // Label the snap
        strcpy(labelcmd, "convert /home/pi/snaps/snap");
        strcat(labelcmd, SnapIndex);
        strcat(labelcmd, ".jpg -pointsize 20 -fill white -draw 'text 5,460 \"Snap ");
        strcat(labelcmd, SnapIndex);
        strcat(labelcmd, "\"' /home/pi/tmp/labelledsnap.jpg");
        system(labelcmd);

        // Display it
        strcpy(fbicmd, "sudo fbi -T 1 -noverbose -a /home/pi/tmp/labelledsnap.jpg >/dev/null 2>/dev/null");
        system(fbicmd);
      }
      LastDisplayedSnap = Snap;
      UpdateWeb();
    }

    if (getTouchSample(&rawX, &rawY, &rawPressure) == 0) continue;

    system("sudo killall fbi >/dev/null 2>/dev/null");  // kill instance of fbi

    TCDisplay = IsImageToBeChanged(rawX, rawY);  // check if touch was previous snap, next snap or exit
    if (TCDisplay != 0)
    {
      Snap = Snap + TCDisplay;
      if (Snap >= SnapNumber)
      {
        Snap = 0;
      }
      if (Snap < 0)
      {
        Snap = SnapNumber - 1;
      }
    }
  }

  // Tidy up and display touch menu
  system("sudo killall fbi >/dev/null 2>/dev/null");  // kill any instance of fbi
}


int IsImageToBeChanged(int x,int y)
{
  // Returns -1 for LHS touch, 0 for centre and 1 for RHS

  TransformTouchMap(x, y);       // Sorts out orientation and approx scaling of the touch map

  if (scaledX <= wscreen / 4)
  {
    return -1;
  }
  else if (scaledX >= 3 * wscreen / 4)
  {
    return 1;
  }
  else
  {
    return 0;
  }
}


/***************************************************************************//**
 * @brief Detects if a mouse is currently connected
 *
 * @param nil
 *
 * @return 0 if connected, 1 if not connected
*******************************************************************************/

int CheckMouse()
{
  FILE *fp;
  char response_line[255];

  fp = popen("ls -l /dev/input | grep 'mouse'", "r");
  if (fp == NULL)
  {
    printf("Failed to run command\n" );
    exit(1);
  }

  // Response is "crw-rw---- 1 root input 13, 32 Apr 29 17:02 mouse0" if present, null if not
  // So, if there is a response, return 0.

  /* Read the output a line at a time - output it. */
  while (fgets(response_line, 250, fp) != NULL)
  {
    if (strlen(response_line) > 1)
    {
      pclose(fp);
      return 0;
    }
  }
  pclose(fp);
  return 1;
}


void Keyboard(char RequestText[63], char InitText[63], int MaxLength)
{
  char EditText[64];
  strcpy (EditText, InitText);
  int token;
  int PreviousMenu;
  int i;
  int CursorPos;
  char thischar[2];
  int KeyboardShift = 1;
  int ShiftStatus = 0;
  char KeyPressed[2];
  char PreCuttext[63];
  char PostCuttext[63];
  bool refreshed;
  
  // Store away currentMenu
  PreviousMenu = CurrentMenu;

  // Trim EditText to MaxLength
  if (strlen(EditText) > MaxLength)
  {
    strncpy(EditText, &EditText[0], MaxLength);
    EditText[MaxLength] = '\0';
  }

  // Set cursor position to next character after EditText
  CursorPos = strlen(EditText);

  // On initial call set Menu to 41
  CurrentMenu = 41;
  int rawX, rawY, rawPressure;
  refreshed = false;

  // Set up text
  //setForeColour(255, 255, 255);    // White text
  //setBackColour(0, 0, 0);          // on Black
  clearScreen(0, 0, 0);
  const font_t *font_ptr = &font_dejavu_sans_28;

  // Look up pitch for W (87), the widest caharcter
  int charPitch = font_ptr->characters[87].render_width;

  for (;;)
  {
    if (!refreshed)
    {
      // Sort Shift changes
      ShiftStatus = 2 - (2 * KeyboardShift); // 0 = Upper, 2 = lower
      for (i = ButtonNumber(CurrentMenu, 0); i <= ButtonNumber(CurrentMenu, 49); i = i + 1)
      {
        if (ButtonArray[i].IndexStatus > 0)  // If button needs to be drawn
        {
          SetButtonStatus(i, ShiftStatus);
        }
      }  

      // Display the keyboard here as it would overwrite the text later
      UpdateWindow();

      // Display Instruction Text
      //setForeColour(255, 255, 255);    // White text
      //setBackColour(0, 0, 0);          // on Black
      Text(10, 420 , RequestText, font_ptr, 0, 0, 0, 255, 255, 255);

      // Blank out the text line to erase the previous text and cursor
      rectangle(10, 320, 780, 40, 0, 0, 0);

      // Display Text for Editing
      for (i = 1; i <= strlen(EditText); i = i + 1)
      {
        strncpy(thischar, &EditText[i-1], 1);
        thischar[1] = '\0';
        if (i > MaxLength)
        {
          //setForeColour(255, 63, 63);    // Red text
          TextMid(i * charPitch, 330, thischar, font_ptr, 0, 0, 0, 255, 63, 63);
        }
        else
        {
          //setForeColour(255, 255, 255);    // White text
          TextMid(i * charPitch, 330, thischar, font_ptr, 0, 0, 0, 255, 255, 255);
        }
        //TextMid2(i * charPitch, 330, thischar, font_ptr);
      }

      // Draw the cursor
      rectangle(12 + charPitch * CursorPos, 320, 2, 40, 255, 255, 255);

      refreshed = true;
    }
    publish();
    UpdateWeb();

    // Wait for key press
    if (getTouchSample(&rawX, &rawY, &rawPressure)==0) continue;
    refreshed = false;

    token = IsMenuButtonPushed(rawX, rawY);
    printf("Keyboard Token %d\n", token);

    // Highlight special keys when touched
    if ((token == 5) || (token == 8) || (token == 9) || (token == 2) || (token == 3)) // Clear, Enter, backspace, L and R arrows
    {
      SetButtonStatus(ButtonNumber(41, token), 1);
      DrawButton(ButtonNumber(41, token));
      UpdateWindow();
      usleep(300000);
      SetButtonStatus(ButtonNumber(41, token), 0);
      DrawButton(ButtonNumber(41, token));
      UpdateWindow();
    }

    if (token == 8)  // Enter pressed
    {
      if (strlen(EditText) > MaxLength) 
      {
        strncpy(KeyboardReturn, &EditText[0], MaxLength);
        KeyboardReturn[MaxLength] = '\0';
      }
      else
      {
        strcpy(KeyboardReturn, EditText);
      }
      CurrentMenu = PreviousMenu;
      printf("Exiting KeyBoard with String \"%s\"\n", KeyboardReturn);
      break;
    }
    else
    {    
      if (KeyboardShift == 1)     // Upper Case
      {
        switch (token)
        {
        case 0:  strcpy(KeyPressed, " "); break;
        case 4:  strcpy(KeyPressed, "-"); break;
        case 10: strcpy(KeyPressed, "Z"); break;
        case 11: strcpy(KeyPressed, "X"); break;
        case 12: strcpy(KeyPressed, "C"); break;
        case 13: strcpy(KeyPressed, "V"); break;
        case 14: strcpy(KeyPressed, "B"); break;
        case 15: strcpy(KeyPressed, "N"); break;
        case 16: strcpy(KeyPressed, "M"); break;
        case 17: strcpy(KeyPressed, ","); break;
        case 18: strcpy(KeyPressed, "."); break;
        case 19: strcpy(KeyPressed, "/"); break;
        case 20: strcpy(KeyPressed, "A"); break;
        case 21: strcpy(KeyPressed, "S"); break;
        case 22: strcpy(KeyPressed, "D"); break;
        case 23: strcpy(KeyPressed, "F"); break;
        case 24: strcpy(KeyPressed, "G"); break;
        case 25: strcpy(KeyPressed, "H"); break;
        case 26: strcpy(KeyPressed, "J"); break;
        case 27: strcpy(KeyPressed, "K"); break;
        case 28: strcpy(KeyPressed, "L"); break;
        case 30: strcpy(KeyPressed, "Q"); break;
        case 31: strcpy(KeyPressed, "W"); break;
        case 32: strcpy(KeyPressed, "E"); break;
        case 33: strcpy(KeyPressed, "R"); break;
        case 34: strcpy(KeyPressed, "T"); break;
        case 35: strcpy(KeyPressed, "Y"); break;
        case 36: strcpy(KeyPressed, "U"); break;
        case 37: strcpy(KeyPressed, "I"); break;
        case 38: strcpy(KeyPressed, "O"); break;
        case 39: strcpy(KeyPressed, "P"); break;
        case 40: strcpy(KeyPressed, "1"); break;
        case 41: strcpy(KeyPressed, "2"); break;
        case 42: strcpy(KeyPressed, "3"); break;
        case 43: strcpy(KeyPressed, "4"); break;
        case 44: strcpy(KeyPressed, "5"); break;
        case 45: strcpy(KeyPressed, "6"); break;
        case 46: strcpy(KeyPressed, "7"); break;
        case 47: strcpy(KeyPressed, "8"); break;
        case 48: strcpy(KeyPressed, "9"); break;
        case 49: strcpy(KeyPressed, "0"); break;
        }
      }
      else                          // Lower Case
      {
        switch (token)
        {
        case 0:  strcpy(KeyPressed, " "); break;
        case 4:  strcpy(KeyPressed, "_"); break;
        case 10: strcpy(KeyPressed, "z"); break;
        case 11: strcpy(KeyPressed, "x"); break;
        case 12: strcpy(KeyPressed, "c"); break;
        case 13: strcpy(KeyPressed, "v"); break;
        case 14: strcpy(KeyPressed, "b"); break;
        case 15: strcpy(KeyPressed, "n"); break;
        case 16: strcpy(KeyPressed, "m"); break;
        case 17: strcpy(KeyPressed, "!"); break;
        case 18: strcpy(KeyPressed, "."); break;
        case 19: strcpy(KeyPressed, "?"); break;
        case 20: strcpy(KeyPressed, "a"); break;
        case 21: strcpy(KeyPressed, "s"); break;
        case 22: strcpy(KeyPressed, "d"); break;
        case 23: strcpy(KeyPressed, "f"); break;
        case 24: strcpy(KeyPressed, "g"); break;
        case 25: strcpy(KeyPressed, "h"); break;
        case 26: strcpy(KeyPressed, "j"); break;
        case 27: strcpy(KeyPressed, "k"); break;
        case 28: strcpy(KeyPressed, "l"); break;
        case 30: strcpy(KeyPressed, "q"); break;
        case 31: strcpy(KeyPressed, "w"); break;
        case 32: strcpy(KeyPressed, "e"); break;
        case 33: strcpy(KeyPressed, "r"); break;
        case 34: strcpy(KeyPressed, "t"); break;
        case 35: strcpy(KeyPressed, "y"); break;
        case 36: strcpy(KeyPressed, "u"); break;
        case 37: strcpy(KeyPressed, "i"); break;
        case 38: strcpy(KeyPressed, "o"); break;
        case 39: strcpy(KeyPressed, "p"); break;
        case 40: strcpy(KeyPressed, "1"); break;
        case 41: strcpy(KeyPressed, "2"); break;
        case 42: strcpy(KeyPressed, "3"); break;
        case 43: strcpy(KeyPressed, "4"); break;
        case 44: strcpy(KeyPressed, "5"); break;
        case 45: strcpy(KeyPressed, "6"); break;
        case 46: strcpy(KeyPressed, "7"); break;
        case 47: strcpy(KeyPressed, "8"); break;
        case 48: strcpy(KeyPressed, "9"); break;
        case 49: strcpy(KeyPressed, "0"); break;
        }
      }

      // If shift key has been pressed Change Case
      if ((token == 6) || (token == 7))
      {
        if (KeyboardShift == 1)
        {
          KeyboardShift = 0;
        }
        else
        {
          KeyboardShift = 1;
        }
      }
      else if (token == 9)   // backspace
      {
        if (CursorPos == 1)
        {
           // Copy the text to the right of the deleted character
          strncpy(PostCuttext, &EditText[1], strlen(EditText) - 1);
          PostCuttext[strlen(EditText) - 1] = '\0';
          strcpy (EditText, PostCuttext);
          CursorPos = 0;
        }
        if (CursorPos > 1)
        {
          // Copy the text to the left of the deleted character
          strncpy(PreCuttext, &EditText[0], CursorPos - 1);
          PreCuttext[CursorPos-1] = '\0';

          if (CursorPos == strlen(EditText))
          {
            strcpy (EditText, PreCuttext);
          }
          else
          {
            // Copy the text to the right of the deleted character
            strncpy(PostCuttext, &EditText[CursorPos], strlen(EditText));
            PostCuttext[strlen(EditText)-CursorPos] = '\0';

            // Now combine them
            strcat(PreCuttext, PostCuttext);
            strcpy (EditText, PreCuttext);
          }
          CursorPos = CursorPos - 1;
        }
      }
      else if (token == 5)   // Clear
      {
        EditText[0]='\0';
        CursorPos = 0;
      }
      else if (token == 2)   // left arrow
      {
        CursorPos = CursorPos - 1;
        if (CursorPos < 0)
        {
          CursorPos = 0;
        }
      }
      else if (token == 3)   // right arrow
      {
        CursorPos = CursorPos + 1;
        if (CursorPos > strlen(EditText))
        {
          CursorPos = strlen(EditText);
        }
      }
      else if ((token == 0) || (token == 4) || ((token >=10) && (token <= 49)))
      {
        // character Key has been touched, so highlight it for 300 ms
 
        ShiftStatus = 3 - (2 * KeyboardShift); // 1 = Upper, 3 = lower
        SetButtonStatus(ButtonNumber(41, token), ShiftStatus);
        DrawButton(ButtonNumber(41, token));
        //UpdateWindow();
        usleep(300000);
        ShiftStatus = 2 - (2 * KeyboardShift); // 0 = Upper, 2 = lower
        SetButtonStatus(ButtonNumber(41, token), ShiftStatus);
        DrawButton(ButtonNumber(41, token));
        //UpdateWindow();

        if (strlen(EditText) < 30) // Don't let it overflow
        {
        // Copy the text to the left of the insert point
        strncpy(PreCuttext, &EditText[0], CursorPos);
        PreCuttext[CursorPos] = '\0';
          
        // Append the new character to the pre-insert string
        strcat(PreCuttext, KeyPressed);

        // Append any text to the right if it exists
        if (CursorPos == strlen(EditText))
        {
          strcpy (EditText, PreCuttext);
        }
        else
        {
          // Copy the text to the right of the inserted character
          strncpy(PostCuttext, &EditText[CursorPos], strlen(EditText));
          PostCuttext[strlen(EditText)-CursorPos] = '\0';

          // Now combine them
          strcat(PreCuttext, PostCuttext);
          strcpy (EditText, PreCuttext);
        }
        CursorPos = CursorPos+1;
        }
      }
    }
  }
}


int openTouchScreen(int NoDevice)
{
  char sDevice[255];

  sprintf(sDevice, "/dev/input/event%d", NoDevice);
  if(fd != 0) close(fd);
  if ((fd = open(sDevice, O_RDONLY)) > 0)
  {
    return 1;
  }
  else
  {
    return 0;
  }
}


int getTouchScreenDetails(int *screenXmin, int *screenXmax,int *screenYmin,int *screenYmax)
{
  unsigned long bit[EV_MAX][NBITS(KEY_MAX)];
  char name[256] = "Unknown";
  int abs[6] = {0};

  ioctl(fd, EVIOCGNAME(sizeof(name)), name);
  //printf("Input device name: \"%s\"\n", name);

  memset(bit, 0, sizeof(bit));
  ioctl(fd, EVIOCGBIT(0, EV_MAX), bit[0]);
  //printf("Supported events:\n");

  int i,j,k;
  int IsAtouchDevice=0;
  for (i = 0; i < EV_MAX; i++)
  {
    if (test_bit(i, bit[0]))
    {
      //printf("  Event type %d (%s)\n", i, events[i] ? events[i] : "?");
      if (!i) continue;
      ioctl(fd, EVIOCGBIT(i, KEY_MAX), bit[i]);
      for (j = 0; j < KEY_MAX; j++)
      {
        if (test_bit(j, bit[i]))
        {
          //printf("    Event code %d (%s)\n", j, names[i] ? (names[i][j] ? names[i][j] : "?") : "?");
          if(j==330) IsAtouchDevice=1;
          if (i == EV_ABS)
          {
            ioctl(fd, EVIOCGABS(j), abs);
            for (k = 0; k < 5; k++)
            {
              if ((k < 3) || abs[k])
              {
                //printf("     %s %6d\n", absval[k], abs[k]);
                if (j == 0)
                {
                  if ((strcmp(absval[k],"Min  ")==0)) *screenXmin =  abs[k];
                  if ((strcmp(absval[k],"Max  ")==0)) *screenXmax =  abs[k];
                }
                if (j == 1)
                {
                  if ((strcmp(absval[k],"Min  ")==0)) *screenYmin =  abs[k];
                  if ((strcmp(absval[k],"Max  ")==0)) *screenYmax =  abs[k];
                }
              }
            }
          }
        }
      }
    }
  }
  return IsAtouchDevice;
}


void TransformTouchMap(int x, int y)
{
  // This function takes the raw (0 - 4095 on each axis) touch data x and y
  // and transforms it to approx 0 - wscreen and 0 - hscreen in globals scaledX 
  // and scaledY prior to final correction by CorrectTouchMap  

  int shiftX, shiftY;
  double factorX, factorY;

  // Adjust registration of touchscreen for Waveshare
  shiftX=30; // move touch sensitive position left (-) or right (+).  Screen is 700 wide
  shiftY=-5; // move touch sensitive positions up (-) or down (+).  Screen is 480 high

  factorX=-0.4;  // expand (+) or contract (-) horizontal button space from RHS. Screen is 5.6875 wide
  factorY=-0.3;  // expand or contract vertical button space.  Screen is 8.53125 high

  // Switch axes for normal and waveshare displays
  if(Inversed==0) // Tontec35 or Element14_7
  {
    scaledX = x/scaleXvalue;
    scaledY = hscreen-y/scaleYvalue;
  }
  else //Waveshare (inversed)
  {
    scaledX = shiftX+wscreen-y/(scaleXvalue+factorX);

    if(strcmp(DisplayType, "Waveshare4") != 0) //Check for Waveshare 4 inch
    {
      scaledY = shiftY+hscreen-x/(scaleYvalue+factorY);
    }
    else  // Waveshare 4 inch display so flip vertical axis
    {
      scaledY = shiftY+x/(scaleYvalue+factorY); // Vertical flip for 4 inch screen
    }
  }
}


int IsButtonPushed(int NbButton, int x, int y)
{
  TransformTouchMap(x,y);  // Sorts out orientation and approx scaling of the touch map

  //printf("x=%d y=%d scaledx %d scaledy %d sxv %f syv %f Button %d\n",x,y,scaledX,scaledY,scaleXvalue,scaleYvalue, NbButton);

  int margin=10;  // was 20

  if((scaledX<=(ButtonArray[NbButton].x+ButtonArray[NbButton].w-margin))&&(scaledX>=ButtonArray[NbButton].x+margin) &&
    (scaledY<=(ButtonArray[NbButton].y+ButtonArray[NbButton].h-margin))&&(scaledY>=ButtonArray[NbButton].y+margin))
  {
    // ButtonArray[NbButton].LastEventTime=mymillis(); No longer used
    return 1;
  }
  else
  {
    return 0;
  }
}


int IsMenuButtonPushed(int x, int y)
{
  int  i, NbButton, cmo, cmsize;
  NbButton = -1;
  int margin=1;  // was 20 then 10
  cmo = ButtonNumber(CurrentMenu, 0); // Current Menu Button number Offset
  cmsize = ButtonNumber(CurrentMenu + 1, 0) - ButtonNumber(CurrentMenu, 0);
  TransformTouchMap(x,y);       // Sorts out orientation and approx scaling of the touch map

  //printf("x=%d y=%d scaledx %d scaledy %d sxv %f syv %f Button %d\n",x,y,scaledX,scaledY,scaleXvalue,scaleYvalue, NbButton);

  // For each button in the current Menu, check if it has been pushed.
  // If it has been pushed, return the button number.  If nothing valid has been pushed return -1
  // If it has been pushed, do something with the last event time

  for (i = 0; i <cmsize; i++)
  {
    if (ButtonArray[i + cmo].IndexStatus > 0)  // If button has been defined
    {
      //printf("Button %d, ButtonX = %d, ButtonY = %d\n", i, ButtonArray[i + cmo].x, ButtonArray[i + cmo].y);

      if  ((scaledX <= (ButtonArray[i + cmo].x + ButtonArray[i + cmo].w - margin))
        && (scaledX >= ButtonArray[i + cmo].x + margin)
        && (scaledY <= (ButtonArray[i + cmo].y + ButtonArray[i + cmo].h - margin))
        && (scaledY >= ButtonArray[i + cmo].y + margin))  // and touched
      {
        // ButtonArray[NbButton].LastEventTime=mymillis(); No longer used
        NbButton = i;          // Set the button number to return
        break;                 // Break out of loop as button has been found
      }
    }
  }
  return NbButton;
}


int InitialiseButtons()
{
  // Writes 0 to IndexStatus of each button to signify that it should not
  // be displayed.  As soon as a status (text and color) is added, IndexStatus > 0
  int i;
  for (i = 0; i <= MAX_BUTTON; i = i + 1)
  {
    ButtonArray[i].IndexStatus = 0;
  }
  return 1;
}


int AddButton(int x, int y, int w, int h)
{
  button_t *NewButton=&(ButtonArray[IndexButtonInArray]);
  NewButton->x=x;
  NewButton->y=y;
  NewButton->w=w;
  NewButton->h=h;
  NewButton->NoStatus=0;
  NewButton->IndexStatus=0;
  return IndexButtonInArray++;
}


int ButtonNumber(int MenuIndex, int Button)
{
  // Returns the Button Number (0 - 350) from the Menu number and the button position
  int ButtonNumb = 0;

  if (MenuIndex <= 20)  // 20 x 15-button main menus
  {
    ButtonNumb = (MenuIndex - 1) * 15 + Button;
  }
  if ((MenuIndex >= 41) && (MenuIndex <= 41))  // keyboard
  {
    ButtonNumb = 300 + (MenuIndex - 41) * 50 + Button;
  }
  if (MenuIndex == 42) //Edge Case
  {
    ButtonNumb = 350;
  }
  return ButtonNumb;
}


int CreateButton(int MenuIndex, int ButtonPosition)
{
  // Provide Menu number (int 1 - 46), Button Position (0 bottom left, 23 top right)
  // return button number

  // Menus 1 - 20 are classic 15-button menus
  // Menus 21 - 40 are undefined
  // Menu 41 is a keyboard
  // Menu 42 only exists as a boundary for Menu 41

  int ButtonIndex;
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  int normal_width = 120;
  int normal_xpos = 640;

  ButtonIndex = ButtonNumber(MenuIndex, ButtonPosition);

  if ((MenuIndex != 41) && (MenuIndex != 2))   // All except keyboard, Markers
  {
    if (ButtonPosition == 0)  // Capture
    {
      x = 0;
      y = 0;
      w = 90;
      h = 55;
    }

    if ((ButtonPosition > 0) && (ButtonPosition < 9))  // 8 right hand buttons
    {
      x = normal_xpos;
      y = 480 - (ButtonPosition * 60);
      w = normal_width;
      h = 50;
    }
  }
  else if (MenuIndex == 2)  // Marker Menu
  {
    if (ButtonPosition == 0)  // Capture
    {
      x = 0;
      y = 0;
      w = 90;
      h = 50;
    }

    if ((ButtonPosition > 0) && (ButtonPosition < 5))  // 6 right hand buttons
    {
      x = normal_xpos;
      y = 480 - (ButtonPosition * 60);
      w = normal_width;
      h = 50;
    }
    if (ButtonPosition == 5) // Left hand arrow
    {
      x = normal_xpos;  
      y = 480 - (5 * 60);
      w = 50;
      h = 50;
    }
    if (ButtonPosition == 6) // Right hand arrow
    {
      x = 710;  // = normal_xpos + 50 button width + 20 gap
      y = 480 - (5 * 60);
      w = 50;
      h = 50;
    }
    if ((ButtonPosition > 6) && (ButtonPosition < 10))  // Bottom 3 buttons
    {
      x = normal_xpos;
      y = 480 - ((ButtonPosition - 1) * 60);
      w = normal_width;
      h = 50;
    }
  }
  else  // Keyboard
  {
    w = 65;
    h = 59;

    if (ButtonPosition <= 9)  // Space bar and < > - Enter, Bkspc
    {
      switch (ButtonPosition)
      {
      case 0:                   // Space Bar
          y = 0;
          x = 165; // wscreen * 5 / 24;
          w = 362; // wscreen * 11 /24;
          break;
      case 1:                  // Not used
          y = 0;
          x = 528; //wscreen * 8 / 12;
          break;
      case 2:                  // <
          y = 0;
          x = 594; //wscreen * 9 / 12;
          break;
      case 3:                  // >
          y = 0;
          x = 660; // wscreen * 10 / 12;
          break;
      case 4:                  // -
          y = 0;
          x = 726; // wscreen * 11 / 12;
          break;
      case 5:                  // Clear
          y = 0;
          x = 0;
          w = 131; // 2 * wscreen/12;
          break;
      case 6:                 // Left Shift
          y = hscreen/8;
          x = 0;
          break;
      case 7:                 // Right Shift
          y = hscreen/8;
          x = 726; // wscreen * 11 / 12;
          break;
      case 8:                 // Enter
          y = 2 * hscreen/8;
          x = 660; // wscreen * 10 / 12;
          w = 131; // 2 * wscreen/12;
          h = 119;
          break;
      case 9:                 // Backspace
          y = 4 * hscreen / 8;
          x = 693; // wscreen * 21 / 24;
          w = 98; // 3 * wscreen/24;
          break;
      }
    }
    if ((ButtonPosition >= 10) && (ButtonPosition <= 19))  // ZXCVBNM,./
    {
      y = hscreen/8;
      x = (ButtonPosition - 9) * 66;
    }
    if ((ButtonPosition >= 20) && (ButtonPosition <= 29))  // ASDFGHJKL
    {
      y = 2 * hscreen / 8;
      x = ((ButtonPosition - 19) * 66) - 33;
    }
    if ((ButtonPosition >= 30) && (ButtonPosition <= 39))  // QWERTYUIOP
    {
      y = 3 * hscreen / 8;
      x = (ButtonPosition - 30) * 66;
    }
    if ((ButtonPosition >= 40) && (ButtonPosition <= 49))  // 1234567890
    {
      y = 4 * hscreen / 8;
      x = ((ButtonPosition - 39) * 66) - 33;
    }
  }

  button_t *NewButton=&(ButtonArray[ButtonIndex]);
  NewButton->x=x;
  NewButton->y=y;
  NewButton->w=w;
  NewButton->h=h;
  NewButton->NoStatus=0;
  NewButton->IndexStatus=0;

  return (ButtonIndex);
}


int AddButtonStatus(int ButtonIndex, char *Text, color_t *Color)
{
  button_t *Button=&(ButtonArray[ButtonIndex]);
  strcpy(Button->Status[Button->IndexStatus].Text,Text);
  Button->Status[Button->IndexStatus].Color=*Color;
  return Button->IndexStatus++;
}


void AmendButtonStatus(int ButtonIndex, int ButtonStatusIndex, char *Text, color_t *Color)
{
  button_t *Button=&(ButtonArray[ButtonIndex]);
  strcpy(Button->Status[ButtonStatusIndex].Text, Text);
  Button->Status[ButtonStatusIndex].Color=*Color;
}


void DrawButton(int ButtonIndex)
{
  button_t *Button=&(ButtonArray[ButtonIndex]);
  char label[255];
  char line1[15];
  char line2[15];

  // Look up the label
  strcpy(label, Button->Status[Button->NoStatus].Text);

  // Draw the basic button
  rectangle(Button->x, Button->y + 1, Button->w, Button->h, 
    Button->Status[Button->NoStatus].Color.r,
    Button->Status[Button->NoStatus].Color.g,
    Button->Status[Button->NoStatus].Color.b);

  // Set text and background colours
  //setForeColour(255, 255, 255);				   // White text
  //setBackColour(Button->Status[Button->NoStatus].Color.r,
  //              Button->Status[Button->NoStatus].Color.g,
  //              Button->Status[Button->NoStatus].Color.b);

  // Separate button text into 2 lines if required  
  char find = '^';                                  // Line separator is ^
  const char *ptr = strchr(label, find);            // pointer to ^ in string

  if((ptr) && (CurrentMenu != 41))                  // if ^ found then
  {                                                 // 2 lines
    int index = ptr - label;                        // Position of ^ in string
    snprintf(line1, index+1, label);                // get text before ^
    snprintf(line2, strlen(label) - index, label + index + 1);  // and after ^

    // Display the text on the button
    pthread_mutex_lock(&text_lock);
    TextMid(Button->x+Button->w/2, Button->y+Button->h*11/16, line1, &font_dejavu_sans_20,
      Button->Status[Button->NoStatus].Color.r,
      Button->Status[Button->NoStatus].Color.g,
      Button->Status[Button->NoStatus].Color.b, 255, 255, 255);	
    TextMid(Button->x+Button->w/2, Button->y+Button->h*3/16, line2, &font_dejavu_sans_20,
      Button->Status[Button->NoStatus].Color.r,
      Button->Status[Button->NoStatus].Color.g,
      Button->Status[Button->NoStatus].Color.b, 255, 255, 255);	
    pthread_mutex_unlock(&text_lock);
  }
  else                                              // One line only
  {
    pthread_mutex_lock(&text_lock);
    if ((CurrentMenu <= 9) && (CurrentMenu != 4))
    {
      TextMid(Button->x+Button->w/2, Button->y+Button->h/2, label, &font_dejavu_sans_20,
      Button->Status[Button->NoStatus].Color.r,
      Button->Status[Button->NoStatus].Color.g,
      Button->Status[Button->NoStatus].Color.b, 255, 255, 255);
    }
    else if (CurrentMenu == 41)  // Keyboard
    {
      TextMid(Button->x+Button->w/2, Button->y+Button->h/2 - hscreen / 64, label, &font_dejavu_sans_28,
      Button->Status[Button->NoStatus].Color.r,
      Button->Status[Button->NoStatus].Color.g,
      Button->Status[Button->NoStatus].Color.b, 255, 255, 255);
    }
    else // fix text size at 20
    {
      TextMid(Button->x+Button->w/2, Button->y+Button->h/2, label, &font_dejavu_sans_20,
      Button->Status[Button->NoStatus].Color.r,
      Button->Status[Button->NoStatus].Color.g,
      Button->Status[Button->NoStatus].Color.b, 255, 255, 255);
    }
    pthread_mutex_unlock(&text_lock);
  }
  //setBackColour(0, 0, 0);  // Back to black!
}


void SetButtonStatus(int ButtonIndex, int Status)
{
  button_t *Button=&(ButtonArray[ButtonIndex]);
  Button->NoStatus=Status;
}


int GetButtonStatus(int ButtonIndex)
{
  button_t *Button=&(ButtonArray[ButtonIndex]);
  return Button->NoStatus;
}


int getTouchSampleThread(int *rawX, int *rawY, int *rawPressure)
{
  int i;
  static bool awaitingtouchstart;
  static bool touchfinished;

  if (touchneedsinitialisation == true)
  {
    awaitingtouchstart = true;
    touchfinished = true;
    touchneedsinitialisation = false;
  }

  /* how many bytes were read */
  size_t rb;

  /* the events (up to 64 at once) */
  struct input_event ev[64];

  if (((strcmp(DisplayType, "Element14_7") == 0) || (strcmp(DisplayType, "Browser") == 0))
      && (strcmp(DisplayType, "dfrobot5") != 0))   // Browser or Element14_7, but not dfrobot5
  {
    // Thread flow blocks here until there is a touch event
    rb = read(fd, ev, sizeof(struct input_event) * 64);

    *rawX = -1;
    *rawY = -1;
    int StartTouch = 0;

    for (i = 0;  i <  (rb / sizeof(struct input_event)); i++)
    {
      if (ev[i].type ==  EV_SYN)
      {
        //printf("Event type is %s%s%s = Start of New Event\n",
        //        KYEL, events[ev[i].type], KWHT);
      }

      else if (ev[i].type == EV_KEY && ev[i].code == 330 && ev[i].value == 1)
      {
        StartTouch = 1;
        //printf("Event type is %s%s%s & Event code is %sTOUCH(330)%s & Event value is %s1%s = Touch Starting\n",
        //        KYEL,events[ev[i].type],KWHT,KYEL,KWHT,KYEL,KWHT);
      }

      else if (ev[i].type == EV_KEY && ev[i].code == 330 && ev[i].value == 0)
      {
        //StartTouch=0;
        //printf("Event type is %s%s%s & Event code is %sTOUCH(330)%s & Event value is %s0%s = Touch Finished\n",
        //        KYEL,events[ev[i].type],KWHT,KYEL,KWHT,KYEL,KWHT);
      }

      else if (ev[i].type == EV_ABS && ev[i].code == 0 && ev[i].value > 0)
      {
        //printf("Event type is %s%s%s & Event code is %sX(0)%s & Event value is %s%d%s\n",
        //        KYEL, events[ev[i].type], KWHT, KYEL, KWHT, KYEL, ev[i].value, KWHT);
	    *rawX = ev[i].value;
      }

      else if (ev[i].type == EV_ABS  && ev[i].code == 1 && ev[i].value > 0)
      {
        //printf("Event type is %s%s%s & Event code is %sY(1)%s & Event value is %s%d%s\n",
        //        KYEL, events[ev[i].type], KWHT, KYEL, KWHT, KYEL, ev[i].value, KWHT);
        *rawY = ev[i].value;
      }

      else if (ev[i].type == EV_ABS  && ev[i].code == 24 && ev[i].value > 0)
      {
        //printf("Event type is %s%s%s & Event code is %sPressure(24)%s & Event value is %s%d%s\n",
        //        KYEL, events[ev[i].type], KWHT, KYEL, KWHT, KYEL, ev[i].value,KWHT);
        *rawPressure = ev[i].value;
      }

      if((*rawX != -1) && (*rawY != -1) && (StartTouch == 1))  // 1a
      {
        // Inversion required if toucscreen has been inverted.  Needs selecting on touchscreen orientation
        if(touch_inverted == true)
        {
          *rawX = 800 - *rawX;
          *rawY = 480 - *rawY;
        }
        printf("7 inch Touchscreen Touch Event: rawX = %d, rawY = %d, rawPressure = %d\n", 
                *rawX, *rawY, *rawPressure);
        return 1;
      }
    }
  }

  if (strcmp(DisplayType, "dfrobot5") == 0)
  {
    // Program flow blocks here until there is a touch event
    rb = read(fd, ev, sizeof(struct input_event) * 64);

    if (awaitingtouchstart == true)
    {    
      *rawX = -1;
      *rawY = -1;
      touchfinished = false;
    }

    for (i = 0;  i <  (rb / sizeof(struct input_event)); i++)
    {
      //printf("rawX = %d, rawY = %d, rawPressure = %d, \n\n", *rawX, *rawY, *rawPressure);

      if (ev[i].type ==  EV_SYN)
      {
        //printf("Event type is %s%s%s = Start of New Event\n",
        //        KYEL, events[ev[i].type], KWHT);
      }

      else if (ev[i].type == EV_KEY && ev[i].code == 330 && ev[i].value == 1)
      {
        awaitingtouchstart = false;
        touchfinished = false;

        //printf("Event type is %s%s%s & Event code is %sTOUCH(330)%s & Event value is %s1%s = Touch Starting\n",
        //        KYEL,events[ev[i].type],KWHT,KYEL,KWHT,KYEL,KWHT);
      }

      else if (ev[i].type == EV_KEY && ev[i].code == 330 && ev[i].value == 0)
      {
        awaitingtouchstart = false;
        touchfinished = true;

        //printf("Event type is %s%s%s & Event code is %sTOUCH(330)%s & Event value is %s0%s = Touch Finished\n",
        //        KYEL,events[ev[i].type],KWHT,KYEL,KWHT,KYEL,KWHT);
      }

      else if (ev[i].type == EV_ABS && ev[i].code == 0 && ev[i].value > 0)
      {
        //printf("Event type is %s%s%s & Event code is %sX(0)%s & Event value is %s%d%s\n",
        //        KYEL, events[ev[i].type], KWHT, KYEL, KWHT, KYEL, ev[i].value, KWHT);
        *rawX = ev[i].value;
      }

      else if (ev[i].type == EV_ABS  && ev[i].code == 1 && ev[i].value > 0)
      {
        //printf("Event type is %s%s%s & Event code is %sY(1)%s & Event value is %s%d%s\n",
        //        KYEL, events[ev[i].type], KWHT, KYEL, KWHT, KYEL, ev[i].value, KWHT);
        *rawY = ev[i].value;
      }

      else if (ev[i].type == EV_ABS  && ev[i].code == 24 && ev[i].value > 0)
      {
        //printf("Event type is %s%s%s & Event code is %sPressure(24)%s & Event value is %s%d%s\n",
        //        KYEL, events[ev[i].type], KWHT, KYEL, KWHT, KYEL, ev[i].value,KWHT);
        *rawPressure = ev[i].value;
      }

      if((*rawX != -1) && (*rawY != -1) && (touchfinished == true))  // 1a
      {
        printf("DFRobot Touch Event: rawX = %d, rawY = %d, rawPressure = %d\n", 
                *rawX, *rawY, *rawPressure);
        awaitingtouchstart = true;
        touchfinished = false;
        return 1;
      }
    }
  }
  return 0;
}


int getTouchSample(int *rawX, int *rawY, int *rawPressure)
{
  while (true)
  {
    if (TouchTrigger == 1)
    {
      *rawX = TouchX;
      *rawY = TouchY;
      *rawPressure = TouchPressure;
      printf("Touchtrigger was 1\n");
      TouchTrigger = 0;
      return 1;
    }
    else if ((webcontrol == true) && (strcmp(WebClickForAction, "yes") == 0))
    {
      *rawX = web_x;
      *rawY = web_y;
      *rawPressure = 0;
      strcpy(WebClickForAction, "no");
      printf("Web rawX = %d, rawY = %d, rawPressure = %d\n", *rawX, *rawY, *rawPressure);
      return 1;
    }
    else if (MouseClickForAction == true)
    {
      *rawX = mouse_x;
      *rawY = 479 - mouse_y;
      *rawPressure = 0;
      MouseClickForAction = false;
      printf("Mouse rawX = %d, rawY = %d, rawPressure = %d\n", *rawX, *rawY, *rawPressure);
      return 1;
    }
    else if (FalseTouch == true)
    {
      *rawX = web_x;
      *rawY = web_y;
      *rawPressure = 0;
      FalseTouch = false;
      printf("False Touch prompted by other event\n");
      return 1;
    }
    else
    {
      usleep(1000);
    }
  }
  return 0;
}


void UpdateWindow()    // Paint each defined button
{
  int i;
  int first;
  int last;

  // Draw a black rectangle where the buttons are to erase them
  rectangle(620, 0, 160, 480, 0, 0, 0);
  
  // Draw each button in turn
  first = ButtonNumber(CurrentMenu, 0);
  last = ButtonNumber(CurrentMenu + 1 , 0) - 1;

  for(i = first; i <= last; i++)
  {
    if (ButtonArray[i].IndexStatus > 0)  // If button needs to be drawn
    {
      DrawButton(i);                     // Draw the button
    }
  }
  publish();
  UpdateWeb();
}


void wait_touch()
// Wait for Screen touch, ignore position, but then move on
// Used to let user acknowledge displayed text
{
  int rawX, rawY, rawPressure;
  printf("wait_touch called\n");

  // Check if screen touched, if not, wait 0.1s and check again
  while(getTouchSample(&rawX, &rawY, &rawPressure)==0)
  {
    usleep(100000);
  }
  // Screen has been touched
  printf("wait_touch exit\n");
}


//void MsgBox4(char *message1, char *message2, char *message3, char *message4)
//{
//  // Display a 4-line message
//  setForeColour(255, 255, 255);    // White text
//  setBackColour(0, 0, 0);          // on Black
//  const font_t *font_ptr = &font_dejavu_sans_28;
//  int txtht =  font_ptr->ascent;
//  int linepitch = (14 * txtht) / 10;

//  clearScreen();
//  TextMid2(wscreen / 2, hscreen - (linepitch * 2), message1, font_ptr);
//  TextMid2(wscreen / 2, hscreen - 2 * (linepitch * 2), message2, font_ptr);
//  TextMid2(wscreen / 2, hscreen - 3 * (linepitch * 2), message3, font_ptr);
//  TextMid2(wscreen / 2, hscreen - 4 * (linepitch * 2), message4, font_ptr);
//  UpdateWeb();
//}


void CalculateMarkers()
{
  int maxy;
  int xformaxy = 0;
  char markerlevel[31];
  char markerfreq[31];
  char markerTitle[31] = "Marker";
  char markerRL[31];
  char markerVSWR[31];
  float markerlev;
  float markerf;
  float RLMag;
  float RLdB;
  float vswr;

  // Deal with gain and phase graphs
  if ((strcmp(Mode, "gain") == 0) || (strcmp(Mode, "phase") == 0))
  {
    switch (markermode)  // 2 peak, 3, null, 4 man, 7 off
    {
      case 2:  // peak
        maxy = 0;
        for (i = 50; i < 450; i++)
        {
           if((y[i] + 1) > maxy)
           {
             maxy = y[i] + 1;
             xformaxy = i;
           }
        }
      break;

      case 3:  // null
        maxy = 400;
        for (i = 50; i < 450; i++)
        {
          if((y[i] + 1) < maxy)
          {
            maxy = y[i] + 1;
            xformaxy = i;
          }
        }
      break;

      case 4:  // manual
        maxy = 0;
        maxy = y[manualmarkerx] + 1;
        xformaxy = manualmarkerx;
      break;
    }

    // No smoothing required 

    markerx = 100 + xformaxy;
    markery = 410 - maxy;

    // Calculate dB level
    markerlev = ((float)(410 - markery) / 5) - 80.0;

    // Correct marker for attenuator and normalisation
    if (normalised == false)
    {
      markerlev = markerlev - atten;
    }
    else
    {
      markerlev = markerlev - normlevel + normlabel;
    }

    // Blank the Menu title (button 1)
    rectangle(620, 420, 160, 60, 0, 0, 0);

    // Display the marker level
    pthread_mutex_lock(&text_lock);
    snprintf(markerlevel, 31, "Mkr %0.1f dB", markerlev);
    TextMid(700, 450, markerlevel, &font_dejavu_sans_18, 0, 0, 0, 255, 255, 255);
    pthread_mutex_unlock(&text_lock);

    // Display the marker frequency
    markerf = (float)((((markerx - 100) * (stopfreq - startfreq)) / 500 + startfreq)) / 1000.0; 
    snprintf(markerfreq, 31, "%0.2f MHz", markerf);
    pthread_mutex_lock(&text_lock);
    TextMid(700, 425, markerfreq, &font_dejavu_sans_18, 0, 0, 0, 255, 255, 255);
    pthread_mutex_unlock(&text_lock);
  }

  // Put marker data on LHS for smith chart
  if (strcmp(Mode, "smith") == 0)
  {
    switch (markermode)
    {
      case 4:  // manual
       // Constrain Manual Marker for stride of 25
        if (stride == 25)
        {
          while (manualmarkerx % 25 > 0)
          {
            manualmarkerx++;
          }
          if (manualmarkerx > 475)
          {
            manualmarkerx = 475;
          }
        }
        else // Constrain Manual Marker for stride of 10
        {
          while (manualmarkerx % 10 > 0)
          {
            manualmarkerx++;
          }
          if (manualmarkerx > 490)
          {
            manualmarkerx = 490;
          }
        }

        maxy = 0;
        maxy = y[manualmarkerx] + 1;
        xformaxy = manualmarkerx;
        break;
    }

    smithmarkerx = smith_x[xformaxy];
    smithmarkery = smith_y[xformaxy];

    // Paint Marker info at Left Hand side
   
    // Blank previous info
    rectangle(10, 360, 150, 120, 0, 0, 0);

    // Title
    TextMid(80, 450, markerTitle, &font_dejavu_sans_18, 0, 0, 0, 255, 255, 255);

    // Frequency
    markerf = (float)((((xformaxy) * (stopfreq - startfreq)) / 500 + startfreq)) / 1000.0; 
    snprintf(markerfreq, 31, "%0.2f MHz", markerf);
    TextMid(80, 425, markerfreq, &font_dejavu_sans_18, 0, 0, 0, 255, 255, 255);

    // Return Loss
    RLMag = sqrt( (float)(((smith_x[xformaxy] - 350) * (smith_x[xformaxy] - 350)) + ((smith_y[xformaxy] - 270) * (smith_y[xformaxy] - 270)) )) / 200;
    if (RLMag < 0.005)
    {
      RLdB = -46.0;
    }
    else
    {
      RLdB = 20 * log10(RLMag);
    }
    snprintf(markerRL, 31, "RL %0.1f dB", RLdB);
    TextMid(80, 400, markerRL, &font_dejavu_sans_18, 0, 0, 0, 255, 255, 255);

    // VSWR
    vswr = (1 + RLMag) / (1 - RLMag);
    snprintf(markerVSWR, 31, "SWR %0.1f : 1", vswr);
    TextMid(80, 375, markerVSWR, &font_dejavu_sans_18, 0, 0, 0, 255, 255, 255);
  }
}


void Normalise()
{
  if (strcmp(Mode, "gain") == 0)
  {
    normleveloffset = 400 + normlevel * 5;  // 0 = screen bottom, 400 = screen top
  }
  if (strcmp(Mode, "phase") == 0)
  {
    normleveloffset = 200;
  }

  normalise_requested = true;

  SetButtonStatus(ButtonNumber(13, 5), 2);
  UpdateWindow();

  while (normalised == false)    // Wait for the end of the measurement scan
  {
    usleep(10);
  }
  
  SetButtonStatus(ButtonNumber(13, 5), 1);
  DrawYaxisLabels();
  UpdateWindow();
}


void SetFreq(int button)
{

  char RequestText[64];
  char InitText[63];
  bool IsValid = false;
  float test_value = 0.0;
  div_t div_10;
  div_t div_100;
  div_t div_1000;
  char ValueToSave[63];
  
  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  switch (button)
  {
    case 2:                                                       // Keyboard Entry of Centre Freq
      // Define request string
      strcpy(RequestText, "Enter new centre frequency in MHz");

      // Define initial value and convert to MHz
      div_10 = div(centrefreq, 10);
      div_1000 = div(centrefreq, 1000);

      if(div_10.rem != 0)  // last character not zero, so make answer of form xxx.xxx
      {
        snprintf(InitText, 10, "%d.%03d", div_1000.quot, div_1000.rem);
      }
      else
      {
        div_100 = div(centrefreq, 100);

        if(div_100.rem != 0)  // last but one character not zero, so make answer of form xxx.xx
        {
          snprintf(InitText, 31, "%d.%02d", div_1000.quot, div_1000.rem / 10);
        }
        else
        {
          if(div_1000.rem != 0)  // last but two character not zero, so make answer of form xxx.x
          {
            snprintf(InitText, 31, "%d.%d", div_1000.quot, div_1000.rem / 100);
          }
          else  // integer MHz, so just xxx (no dp)
          {
            snprintf(InitText, 10, "%d", div_1000.quot);
          }
        }
      }

      // Ask for the new value
      while (IsValid == false)
      {
        Keyboard(RequestText, InitText, 10);
        if (strlen(KeyboardReturn) != 0)
        {
          test_value = atof(KeyboardReturn);
          if ((test_value >= 10.0) && (test_value <= 25000.0)) // 10 MHz to 25 GHz
          {
            IsValid = true;
            centrefreq = (int)((1000 * atof(KeyboardReturn)) + 0.1);
          }
        }
      }

      snprintf(ValueToSave, 63, "%d", centrefreq);
      SetConfigParam(PATH_VNA_CONFIG, "centrefreq", ValueToSave);
      printf("CentreFreq set to %d \n", centrefreq);
      break;
    case 3:                                                       // 146
      centrefreq = 145000;
      snprintf(ValueToSave, 63, "%d", centrefreq);
      SetConfigParam(PATH_VNA_CONFIG, "centrefreq", ValueToSave);
      printf("CentreFreq set to %d \n", centrefreq);
      break;
    case 4:                                                       // 437
      centrefreq = 435000;
      snprintf(ValueToSave, 63, "%d", centrefreq);
      SetConfigParam(PATH_VNA_CONFIG, "centrefreq", ValueToSave);
      printf("CentreFreq set to %d \n", centrefreq);
      break;
    case 5:                                                       // 1255
      centrefreq = 1250000;
      snprintf(ValueToSave, 63, "%d", centrefreq);
      SetConfigParam(PATH_VNA_CONFIG, "centrefreq", ValueToSave);
      printf("CentreFreq set to %d \n", centrefreq);
      break;
    case 6:                                                       // 2400
      centrefreq = 2400000;
      snprintf(ValueToSave, 63, "%d", centrefreq);
      SetConfigParam(PATH_VNA_CONFIG, "centrefreq", ValueToSave);
      printf("CentreFreq set to %d \n", centrefreq);
      break;
    default:
      break;
  }

  startfreq = centrefreq + freqspan / 2;
  stopfreq = centrefreq - freqspan / 2;

  if ((centrefreq < ((LimeCalFreq * 9) / 10)) || (centrefreq > ((LimeCalFreq * 11) / 10)))
  {
    CalibrateSource();
    LimeCalFreq = centrefreq;
  }

  // Tidy up, paint around the screen and then unfreeze
  DrawEmptyScreen();  // 
  DrawYaxisLabels();  // dB calibration on LHS
  DrawSettings();     // Start, Stop, Ref level and Title
  freeze = false;
}


void SetSpan(int button)
{

  char RequestText[64];
  char InitText[63];
  bool IsValid = false;
  float test_value = 0.0;
  div_t div_10;
  div_t div_100;
  div_t div_1000;
  char ValueToSave[63];
  
  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  switch (button)
  {
    case 2:                                                       // Keyboard Entry of Span Width
      // Define request string
      strcpy(RequestText, "Enter new scan width in MHz");

      // Define initial value and convert to MHz
      div_10 = div(freqspan, 10);
      div_1000 = div(freqspan, 1000);

      if(div_10.rem != 0)  // last character not zero, so make answer of form xxx.xxx
      {
        snprintf(InitText, 10, "%d.%03d", div_1000.quot, div_1000.rem);
      }
      else
      {
        div_100 = div(freqspan, 100);

        if(div_100.rem != 0)  // last but one character not zero, so make answer of form xxx.xx
        {
          snprintf(InitText, 31, "%d.%02d", div_1000.quot, div_1000.rem / 10);
        }
        else
        {
          if(div_1000.rem != 0)  // last but two character not zero, so make answer of form xxx.x
          {
            snprintf(InitText, 31, "%d.%d", div_1000.quot, div_1000.rem / 100);
          }
          else  // integer MHz, so just xxx (no dp)
          {
            snprintf(InitText, 10, "%d", div_1000.quot);
          }
        }
      }

      // Ask for the new value
      while (IsValid == false)
      {
        Keyboard(RequestText, InitText, 10);
        if (strlen(KeyboardReturn) != 0)
        {
          test_value = atof(KeyboardReturn);
          if ((test_value >= 1.0) && (test_value <= 6000.0)) // 1 MHz to 6 GHz
          {
            IsValid = true;
            freqspan = (int)((1000 * atof(KeyboardReturn)) + 0.1);
          }
        }
      }

      snprintf(ValueToSave, 63, "%d", freqspan);
      SetConfigParam(PATH_VNA_CONFIG, "freqspan", ValueToSave);
      printf("FreqSpan set to %d \n", freqspan);
      break;
    case 3:                                                       // 10 MHz
      freqspan = 10000;
      snprintf(ValueToSave, 63, "%d", freqspan);
      SetConfigParam(PATH_VNA_CONFIG, "freqspan", ValueToSave);
      printf("freqspan set to %d \n", freqspan);
      break;
    case 4:                                                       // 20 MHz
      freqspan = 20000;
      snprintf(ValueToSave, 63, "%d", freqspan);
      SetConfigParam(PATH_VNA_CONFIG, "freqspan", ValueToSave);
      printf("freqspan set to %d \n", freqspan);
      break;
    case 5:                                                       // 50 MHz
      freqspan = 50000;
      snprintf(ValueToSave, 63, "%d", freqspan);
      SetConfigParam(PATH_VNA_CONFIG, "freqspan", ValueToSave);
      printf("freqspan set to %d \n", freqspan);
      break;
    case 6:                                                       // 100 MHz
      freqspan = 100000;
      snprintf(ValueToSave, 63, "%d", freqspan);
      SetConfigParam(PATH_VNA_CONFIG, "freqspan", ValueToSave);
      printf("freqspan set to %d \n", freqspan);
      break;
  }

  startfreq = centrefreq + freqspan / 2;
  stopfreq = centrefreq - freqspan / 2;

  // Tidy up, paint around the screen and then unfreeze
  DrawEmptyScreen();  // 
  DrawYaxisLabels();  // dB calibration on LHS
  DrawSettings();     // Start, Stop, Ref level and Title
  freeze = false;
}


void SetPoints(int button)
{
  char ValueToSave[63];
  
  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  switch (button)
  {
    case 2:                                                       // 500
      points = 500;
      break;
    case 3:                                                       // 250
      points = 250;
      break;
    case 4:                                                       // 100
      points = 100;
      break;
    case 5:                                                       // 50
      points = 50;
      break;
    case 6:                                                       // 20
      points = 20;
      break;
  }

  snprintf(ValueToSave, 63, "%d", points);
  SetConfigParam(PATH_VNA_CONFIG, "points", ValueToSave);
  printf("points set to %d \n", points);

  stride = 500 / points;

  // Tidy up, paint around the screen and then unfreeze
  DrawEmptyScreen();  // 
  DrawYaxisLabels();  // dB calibration on LHS
  DrawSettings();     // Start, Stop, Ref level and Title
  freeze = false;
}


void SetMode(int button)
{
  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  switch (button)
  {
    case 2:                                                       // gain
      strcpy(Mode, "gain");
      break;
    case 3:                                                       // phase
      strcpy(Mode, "phase");
      break;
    case 4:                                                       // smith
      strcpy(Mode, "smith");
      break;
  }

  SetConfigParam(PATH_VNA_CONFIG, "mode", Mode);
  printf("Mode set to %s \n", Mode);

  // Unfreeze
  ModeChanged = true;
  freeze = false;
}


void SetTitle()
{
  char RequestText[64];
  char InitText[63];

  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  strcpy(RequestText, "Enter the title to be displayed on this plot");
  if(strcmp(PlotTitle, "-") == 0)           // Active Blank
  {
    InitText[0] = '\0';
  }
  else
  {
    snprintf(InitText, 63, "%s", PlotTitle);
  }

  Keyboard(RequestText, InitText, 40);
  
  if(strlen(KeyboardReturn) > 0)
  {
    strcpy(PlotTitle, KeyboardReturn);
  }
  else
  {
    strcpy(PlotTitle, "-");
  }

  SetConfigParam(PATH_VNA_CONFIG, "title", PlotTitle);
  printf("Plot Title set to: %s\n", KeyboardReturn);

  // Tidy up, paint around the screen and then unfreeze
  DrawEmptyScreen();  // 
  DrawYaxisLabels();  // dB calibration on LHS
  DrawSettings();     // Start, Stop, Centre and Title
  freeze = false;
}


void SetNormLevel(int button)
{
  char RequestText[64];
  char InitText[63];
  bool IsValid = false;

  char ValueToSave[63];
  
  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  switch (button)
  {
    case 4:                                            // Select normalised y Pos
      // Define request string
      strcpy(RequestText, "Enter new Normalised Y pos (Range 0 to -80)");

      // Define initial value 
      snprintf(InitText, 10, "%d", normlevel);

      while (IsValid == false)
      {
        Keyboard(RequestText, InitText, 4);
        if (strlen(KeyboardReturn) == 0)
        {
          IsValid = false;
        }
        else
        {
          normlevel = atoi(KeyboardReturn);
          if ((normlevel >= -80) && (normlevel <= 0))
          {
            IsValid = true;
          }
          else
          {
            IsValid = false;
          }
        }
      }
      snprintf(ValueToSave, 63, "%d", normlevel);
      SetConfigParam(PATH_VNA_CONFIG, "normlevel", ValueToSave);
      printf("Normalisation Level set to: %d\n", normlevel);
      break;
    case 5:                                            // Select normalised y Pos
      // Define request string
      strcpy(RequestText, "Enter new Normalised Y label (Range 100 to -100)");

      // Define initial value 
      snprintf(InitText, 10, "%d", normlabel);

      while (IsValid == false)
      {
        Keyboard(RequestText, InitText, 4);
        if (strlen(KeyboardReturn) == 0)
        {
          IsValid = false;
        }
        else
        {
          normlabel = atoi(KeyboardReturn);
          if ((normlabel >= -100) && (normlabel <= 100))
          {
            IsValid = true;
          }
          else
          {
            IsValid = false;
          }
        }
      }
      snprintf(ValueToSave, 63, "%d", normlabel);
      SetConfigParam(PATH_VNA_CONFIG, "normlabel", ValueToSave);
      printf("Normalisation Label set to: %d\n", normlabel);
      break;
  }

  // Tidy up, paint around the screen and then unfreeze
  DrawEmptyScreen();  // 
  DrawYaxisLabels();  // dB calibration on LHS
  DrawSettings();     // Start, Stop, Ref level and Title
  freeze = false;
}


void SetLimeGain()
{
  char RequestText[64];
  char InitText[63];
  bool IsValid = false;

  char ValueToSave[63];
  
  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  // Define request string
  strcpy(RequestText, "Enter new Lime Gain (OP level) (Range 0 to 100)");

  // Define initial value 
  snprintf(InitText, 10, "%d", LimeGain);

  while (IsValid == false)
  {
    Keyboard(RequestText, InitText, 4);
    if (strlen(KeyboardReturn) == 0)
    {
      IsValid = false;
    }
    else
    {
      LimeGain = atoi(KeyboardReturn);
      if ((LimeGain >= 0) && (LimeGain <= 100))
      {
        IsValid = true;
      }
      else
      {
        IsValid = false;
      }
    }
  }
  snprintf(ValueToSave, 63, "%d", LimeGain);
  SetConfigParam(PATH_VNA_CONFIG, "limegain", ValueToSave);
  printf("LimeGain set to: %d\n", LimeGain);

  if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, (float)LimeGain * 0.01) != 0)  // set gain to output level
  {
    printf("Error - unable to set Lime Gain\n");
  }

  // Tidy up, paint around the screen and then unfreeze
  DrawEmptyScreen();  // 
  DrawYaxisLabels();  // dB calibration on LHS
  DrawSettings();     // Start, Stop, Ref level and Title
  LimeOPOn = false;   // Triggers gain change
  freeze = false;
}


void SetLimeRXGain()
{
  char RequestText[64];
  char InitText[63];
  bool IsValid = false;

  char ValueToSave[63];
  
  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  // Define request string
  strcpy(RequestText, "Enter new Lime Input Gain (Range 0 to 100)");

  // Define initial value 
  snprintf(InitText, 10, "%d", LimeRXGain);

  while (IsValid == false)
  {
    Keyboard(RequestText, InitText, 4);
    if (strlen(KeyboardReturn) == 0)
    {
      IsValid = false;
    }
    else
    {
      LimeRXGain = atoi(KeyboardReturn);
      if ((LimeRXGain >= 0) && (LimeRXGain <= 100))
      {
        IsValid = true;
      }
      else
      {
        IsValid = false;
      }
    }
  }
  snprintf(ValueToSave, 63, "%d", LimeRXGain);
  SetConfigParam(PATH_VNA_CONFIG, "limerxgain", ValueToSave);
  printf("LimeRXGain set to: %d\n", LimeRXGain);

  if (LMS_SetNormalizedGain(device, LMS_CH_RX, 0, (float)LimeGain * 0.01) != 0)  // set gain to output level
  {
    printf("Error - unable to set Lime Gain\n");
  }

  // Tidy up, paint around the screen and then unfreeze
  DrawEmptyScreen();  // 
  DrawYaxisLabels();  // dB calibration on LHS
  DrawSettings();     // Start, Stop, Ref level and Title
  LimeOPOn = false;   // Triggers gain change
  freeze = false;
}


void SetPlutoPwr()
{
  char RequestText[64];
  char InitText[63];
  bool IsValid = false;

  char ValueToSave[63];
  
  // Stop the scan at the end of the current one and wait for it to stop
  freeze = true;
  while(! frozen)
  {
    usleep(10);                                   // wait till the end of the scan
  }

  // Define request string
  strcpy(RequestText, "Enter new Pluto Power (level) (Range 0 to -70)");

  // Define initial value 
  snprintf(InitText, 31, "%d", PlutoPwr * -1);

  while (IsValid == false)
  {
    Keyboard(RequestText, InitText, 4);
    if (strlen(KeyboardReturn) == 0)
    {
      IsValid = false;
    }
    else
    {
      PlutoPwr = -1 * atoi(KeyboardReturn);
      if ((PlutoPwr >= 0) && (PlutoPwr <= 70))
      {
        IsValid = true;
      }
      else
      {
        IsValid = false;
      }
    }
  }
  snprintf(ValueToSave, 63, "%d", PlutoPwr);
  SetConfigParam(PATH_VNA_CONFIG, "plutopwr", ValueToSave);
  printf("PlutoPwr set to: %d\n", PlutoPwr);

  // Set Pluto Power here

//       if (LMS_SetNormalizedGain(device, LMS_CH_TX, 0, (float)LimeGain * 0.01) != 0)  // set gain to output level
//          {
//            printf("Error - unable to set Lime Gain\n");
//          }


  // Tidy up, paint around the screen and then unfreeze
  DrawEmptyScreen();  // 
  DrawYaxisLabels();  // dB calibration on LHS
  DrawSettings();     // Start, Stop, Ref level and Title
  freeze = false;
}


//////////////////////////////////////// DEAL WITH TOUCH EVENTS //////////////////////////////////////


void *WaitButtonEvent(void * arg)
{
  int  rawPressure;
  int increment;

  for (;;)
  {
    while(getTouchSample(&rawX, &rawY, &rawPressure)==0)
    {
      usleep(10);                                   // wait without burnout
    }

    printf("x=%d y=%d\n", rawX, rawY);
    i = IsMenuButtonPushed(rawX, rawY);
    if (i == -1)
    {
      continue;  //Pressed, but not on a button so wait for the next touch
    }
    // Now do the reponses for each Menu in turn

    if (CurrentMenu == 1)  // Main Menu
    {
      printf("Button Event %d, Entering Menu 1 Case Statement\n",i);
      CallingMenu = 1;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Settings
          printf("Settings Menu 3 Requested\n");
          CurrentMenu = 3;
          UpdateWindow();
          break;
        case 3:                                            // Markers
          printf("Markers Menu 2 Requested\n");
          CurrentMenu=2;
          Start_Highlights_Menu2();
          UpdateWindow();
          break;
        case 4:                                            // Mode
          printf("Mode Menu 13 Requested\n");
          CurrentMenu = 13;
          Start_Highlights_Menu13();
          UpdateWindow();
          break;
        case 5:                                            // Config
          printf("Config Menu 10 Requested\n");
          CurrentMenu=10;
          UpdateWindow();
          break;
        case 6:                                            // System
          printf("System Menu 4 Requested\n");
          CurrentMenu=4;
          UpdateWindow();
          break;
        case 7:                                            // Exit to Portsdown Test Equip Menu
          if(PortsdownExitRequested)
          {
            freeze = true;
            usleep(100000);
            //setBackColour(0, 0, 0);
            clearScreen(0, 0, 0);
            UpdateWeb();
            publish();
            usleep(1000000);
            closeScreen();
            cleanexit(207);
          }
          else
          {
            PortsdownExitRequested = true;
            Start_Highlights_Menu1();
            UpdateWindow();
          }
          break;

        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 1 Error\n");
      }
      continue;  // Completed Menu 1 action, go and wait for touch
    }

    if (CurrentMenu == 2)  // Marker Menu
    {
      printf("Button Event %d, Entering Menu 2 Case Statement\n",i);
      CallingMenu = 2;

      // Sort out Marker Manual increment
      if ((strcmp(Mode, "smith") == 0) && (stride == 25))
      {
        increment = 25;
      }
      else
      {
        increment = 10;
      }

      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Peak
          if ((markeron == false) || (markermode != 2))
          {
            markeron = true;
            markermode = i;
            SetButtonStatus(ButtonNumber(CurrentMenu, 2), 1);
            SetButtonStatus(ButtonNumber(CurrentMenu, 3), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 4), 0);
          }
          else
          {
            markeron = false;
            markermode = 7;
            SetButtonStatus(ButtonNumber(CurrentMenu, 2), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 3), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 4), 0);
          }
          Start_Highlights_Menu2();
          UpdateWindow();
          break;
        case 3:                                            // Null
          if ((markeron == false) || (markermode != 3))
          {
            markeron = true;
            markermode = i;
            SetButtonStatus(ButtonNumber(CurrentMenu, 2), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 3), 1);
            SetButtonStatus(ButtonNumber(CurrentMenu, 4), 0);
          }
          else
          {
            markeron = false;
            markermode = 7;
            SetButtonStatus(ButtonNumber(CurrentMenu, 2), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 3), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 4), 0);
          }
          Start_Highlights_Menu2();
          UpdateWindow();
          break;
        case 4:                                            // Manual
          if ((markeron == false) || (markermode != 4))
          {
            markeron = true;
            markermode = i;
            SetButtonStatus(ButtonNumber(CurrentMenu, 2), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 3), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 4), 1);
          }
          else
          {
            markeron = false;
            markermode = 7;
            SetButtonStatus(ButtonNumber(CurrentMenu, 2), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 3), 0);
            SetButtonStatus(ButtonNumber(CurrentMenu, 4), 0);
          }
          Start_Highlights_Menu2();
          UpdateWindow();
          break;
        case 5:                                            // Left Arrow
          if(manualmarkerx > increment)
          {
            manualmarkerx = manualmarkerx - increment;
          }
          break;
        case 6:                                            // Right Arrow
          if(manualmarkerx < (500 - increment))
          {
            manualmarkerx = manualmarkerx + increment;
          }
          break;
        case 7:                                            // Markers off
          markeron = false;
          markermode = i;
          SetButtonStatus(ButtonNumber(CurrentMenu, 2), 0);
          SetButtonStatus(ButtonNumber(CurrentMenu, 3), 0);
          SetButtonStatus(ButtonNumber(CurrentMenu, 4), 0);
          if (strcmp(Mode, "smith") == 0)  // Blank marker info
          {
            rectangle(10, 360, 150, 120, 0, 0, 0);
          }
          Start_Highlights_Menu2();
          UpdateWindow();
          break;
        case 8:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          CurrentMenu=1;
          Start_Highlights_Menu1();
          UpdateWindow();
          break;
        case 9:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 9), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 9), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 2 Error\n");
      }
      continue;  // Completed Menu 2 action, go and wait for touch
    }

    if (CurrentMenu == 3)  // Settings Menu
    {
      printf("Button Event %d, Entering Menu 3 Case Statement\n",i);
      CallingMenu = 3;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Frequency
          printf("Frequency Menu 6 Requested\n");
          CurrentMenu = 6;
          Start_Highlights_Menu6();
          UpdateWindow();
          break;
        case 3:                                            // Span
          printf("Span Menu 7 Requested\n");
          CurrentMenu = 7;
          Start_Highlights_Menu7();
          UpdateWindow();
          break;
        case 4:                                            // Points
          printf("Points Menu 8 Requested\n");
          CurrentMenu = 8;
          Start_Highlights_Menu8();
          UpdateWindow();
          break;
        case 5:                                            // Level
          printf("Level Menu 11 Requested\n");
          CurrentMenu = 11;
          UpdateWindow();
          break;
        case 6:                                            // Input Gain
          printf("Input Gain Menu 12 Requested\n");
          CurrentMenu = 12;
          UpdateWindow();
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          CurrentMenu = 1;
          Start_Highlights_Menu1();
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 3 Error\n");
      }
      continue;  // Completed Menu 3 action, go and wait for touch
    }

    if (CurrentMenu == 4)  //  System Menu
    {
      printf("Button Event %d, Entering Menu 4 Case Statement\n",i);
      CallingMenu = 4;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Snap Viewer
          freeze = true; 
          while (frozen == false)
          {
            usleep(10);
          }
          do_snapcheck();
          initScreen();
          DrawEmptyScreen();
          DrawYaxisLabels();  // dB calibration on LHS
          DrawSettings();     // Start, Stop, Ref level and Title
          UpdateWindow();
          freeze = false;
          break;
        case 3:                                            // Set Title
          SetTitle();
          CurrentMenu = 3;
          UpdateWindow();
          break;
        case 4:                                            // Spare
          break;
        case 5:                                            // Restart this App
          freeze = true;
          usleep(100000);
          clearScreen(0, 0, 0);
          usleep(1000000);
          closeScreen();
          cleanexit(182);
          break;
        case 6:                                            // Shutdown
          freeze = true;
          usleep(100000);
          clearScreen(0, 0, 0);
          usleep(1000000);
          closeScreen();
          system("sudo shutdown now");
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          CurrentMenu = 1;
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 4 Error\n");
      }
      continue;  // Completed Menu 4 action, go and wait for touch
    }

    if (CurrentMenu == 5)  // Source Menu
    {
      printf("Button Event %d, Entering Menu 5 Case Statement\n",i);
      CallingMenu = 5;
      Start_Highlights_Menu5();
      UpdateWindow();
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Lime
          Start_Highlights_Menu5();
          UpdateWindow();
          break;
        case 3:                                            // 
          break;
        case 4:                                            // 
          break;
        case 5:                                            // 
          break;
        case 6:                                            // 
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          CurrentMenu = 1;
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 5 Error\n");
      }
      continue;  // Completed Menu 5 action, go and wait for touch
    }

    if (CurrentMenu == 6)  // Frequency Menu
    {
      printf("Button Event %d, Entering Menu 6 Case Statement\n",i);
      CallingMenu = 6;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Keyboard
        case 3:                                            // 145
        case 4:                                            // 435
        case 5:                                            // 1250
        case 6:                                            // 2400
          SetFreq(i);
          normalised = false;
          Start_Highlights_Menu6();
          UpdateWindow();
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          CurrentMenu = 1;
          Start_Highlights_Menu1();
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 6 Error\n");
      }
      continue;  // Completed Menu 6 action, go and wait for touch
    }
    if (CurrentMenu == 7)  // Span Menu
    {
      printf("Button Event %d, Entering Menu 7 Case Statement\n",i);
      CallingMenu = 7;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Keyboard
        case 3:                                            // 10
        case 4:                                            // 20
        case 5:                                            // 50
        case 6:                                            // 100
          SetSpan(i);
          normalised = false;
          Start_Highlights_Menu7();
          UpdateWindow();          
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          Start_Highlights_Menu1();
          CurrentMenu=1;
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 7 Error\n");
      }
      continue;  // Completed Menu 7 action, go and wait for touch
    }

    if (CurrentMenu == 8)  // Points Menu
    {
      printf("Button Event %d, Entering Menu 8 Case Statement\n",i);
      CallingMenu = 8;
      Start_Highlights_Menu8();
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // 500
        case 3:                                            // 250
        case 4:                                            // 100
        case 5:                                            // 50
        case 6:                                            // 20
          SetPoints(i);
          normalised = false;
          Start_Highlights_Menu8();
          UpdateWindow();          
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          Start_Highlights_Menu1();
          CurrentMenu = 1;
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 8 Error\n");
      }
      continue;  // Completed Menu 8 action, go and wait for touch
    }
    if (CurrentMenu == 9)  // Sensor Menu
    {
      printf("Button Event %d, Entering Menu 9 Case Statement\n",i);
      CallingMenu = 9;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // ad8318-3
          //ChangeSensor(i);
          Start_Highlights_Menu9();
          UpdateWindow();          
          break;
        case 3:                                            // ad8318-5
          //ChangeSensor(i);
          Start_Highlights_Menu9();
          UpdateWindow();          
          break;
        case 4:                                            // ad8318-k
          //ChangeSensor(i);
          UpdateWindow();
          break;
        case 5:                                            // Bolo
          //ChangeSensor(i);
          //Start_Highlights_Menu9();
          //UpdateWindow();
          break;
        case 6:                                            // raw a-d
          //ChangeSensor(i);
          Start_Highlights_Menu9();
          UpdateWindow();          
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          Start_Highlights_Menu1();
          CurrentMenu = 1;
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 9 Error\n");
      }
      continue;  // Completed Menu 9 action, go and wait for touch
    }
    if (CurrentMenu == 10)  // Config Menu
    {
      printf("Button Event %d, Entering Menu 10 Case Statement\n",i);
      CallingMenu = 10;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
       case 2:                                            // Go to Source Menu 5
          printf("Menu 5 Requested\n");
          CurrentMenu = 5;
          //Start_Highlights_Menu5();
          UpdateWindow();
          break;
        case 3:                                            // Go to Sensor Menu 9
          printf("Menu 9 Requested\n");
          CurrentMenu = 9;
          //Start_Highlights_Menu9();
          UpdateWindow();          
          break;
        case 4:                                            // Set Normalised Y Position
        case 5:                                            // Set Normal label
          SetNormLevel(i);
          CurrentMenu = 1 ;
          UpdateWindow();
          break;
          break;
        case 6:                                            // Label
          SetTitle();
          CurrentMenu = 10;
          UpdateWindow();
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          CurrentMenu = 1;
          Start_Highlights_Menu1();
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 10 Error\n");
      }
      continue;  // Completed Menu 10 action, go and wait for touch
    }
    if (CurrentMenu == 11)  // Output Level Menu
    {
      printf("Button Event %d, Entering Menu 11 Case Statement\n",i);
      CallingMenu = 11;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Set Level for Lime
          SetLimeGain();
          normalised = false;
          UpdateWindow();
          break;
        case 3:                                            // Set level for Pluto
          SetPlutoPwr();
          normalised = false;
          UpdateWindow();
          break;
        case 4:                                            // 
          break;
        case 5:                                            // 
          break;
        case 6:                                            // 
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          CurrentMenu = 1;
          Start_Highlights_Menu1();
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 11 Error\n");
      }
      continue;  // Completed Menu 11 action, go and wait for touch
    }
    if (CurrentMenu == 12)  // Input Gain Menu
    {
      printf("Button Event %d, Entering Menu 12 Case Statement\n",i);
      CallingMenu = 12;
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Set Receive Gain for Lime
          SetLimeRXGain();
          normalised = false;
          UpdateWindow();
          break;
        case 3:                                            // Set level for Pluto
          SetPlutoPwr();
          normalised = false;
          UpdateWindow();
          break;
        case 4:                                            // 
          break;
        case 5:                                            // 
          break;
        case 6:                                            // 
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          CurrentMenu = 1;
          Start_Highlights_Menu1();
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 8), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 12 Error\n");
      }
      continue;  // Completed Menu 12 action, go and wait for touch
    }

    if (CurrentMenu == 13)  // Mode Menu
    {
      printf("Button Event %d, Entering Menu 13 Case Statement\n",i);
      CallingMenu = 13;
      Start_Highlights_Menu13();
      switch (i)
      {
        case 0:                                            // Capture Snap
          snap_from_menu();
          break;
        case 2:                                            // Gain
        case 3:                                            // Phase
        case 4:                                            // Smith
          SetMode(i);
          normalised = false;
          Start_Highlights_Menu13();
          UpdateWindow();          
          break;
        case 5:                                            // Normalise
          if (normalised == false)
          {
            Normalise();
            SetButtonStatus(ButtonNumber(CurrentMenu, 5), 1);
            UpdateWindow();
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 5), 0);
            normalised = false;
            DrawYaxisLabels();
            UpdateWindow();
          }
          break;
        case 6:                                            //
          break;
        case 7:                                            // Return to Main Menu
          printf("Main Menu 1 Requested\n");
          Start_Highlights_Menu1();
          CurrentMenu = 1;
          UpdateWindow();
          break;
        case 8:
          if (freeze)
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 13), 0);
            freeze = false;
          }
          else
          {
            SetButtonStatus(ButtonNumber(CurrentMenu, 13), 1);
            freeze = true;
          }
          UpdateWindow();
          break;
        default:
          printf("Menu 13 Error\n");
      }
      continue;  // Completed Menu 13 action, go and wait for touch
    }
  }
  return NULL;
}


/////////////////////////////////////////////// DEFINE THE BUTTONS ///////////////////////////////

void Define_Menu1()  // VNA Main Menu
{
  int button = 0;

  button = CreateButton(1, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(1, 1);
  AddButtonStatus(button, "Main Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(1, 2);
  AddButtonStatus(button, "Set-up", &Blue);

  button = CreateButton(1, 3);
  AddButtonStatus(button, "Markers", &Blue);

  button = CreateButton(1, 4);
  AddButtonStatus(button, "Mode", &Blue);

  button = CreateButton(1, 5);
  AddButtonStatus(button, "Config", &Blue);


  button = CreateButton(1, 6);
  AddButtonStatus(button, "System", &Blue);

  button = CreateButton(1, 7);
  AddButtonStatus(button, "Exit to^Portsdown", &DBlue);
  AddButtonStatus(button, "Exit to^Portsdown", &Red);

  button = CreateButton(1, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Start_Highlights_Menu1()
{
  if (PortsdownExitRequested)
  {
    SetButtonStatus(ButtonNumber(1, 7), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(1, 7), 0);
  }
}


void Define_Menu2()  // VNA Markers
{
  int button = 0;

  button = CreateButton(2, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(2, 1);
  AddButtonStatus(button, "Marker^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(2, 2);
  AddButtonStatus(button, "Peak", &Blue);
  AddButtonStatus(button, "Peak", &Green);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(2, 3);
  AddButtonStatus(button, "Null", &Blue);
  AddButtonStatus(button, "Null", &Green);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(2, 4);
  AddButtonStatus(button, "Manual", &Blue);
  AddButtonStatus(button, "Manual", &Green);

  button = CreateButton(2, 5);
  AddButtonStatus(button, "<-", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(2, 6);
  AddButtonStatus(button, "->", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(2, 7);
  AddButtonStatus(button, "Markers^Off", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(2, 8);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(2, 9);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Start_Highlights_Menu2()
{
  printf("Entered start highlights 2\n");
  if (strcmp(Mode, "smith") == 0)
  {
    SetButtonStatus(ButtonNumber(CurrentMenu, 2), 2);
    SetButtonStatus(ButtonNumber(CurrentMenu, 3), 2);
  }
  else
  {
    if (GetButtonStatus(ButtonNumber(CurrentMenu, 2)) == 1)
    {
      SetButtonStatus(ButtonNumber(CurrentMenu, 2), 1);
    }
    else
    {
      SetButtonStatus(ButtonNumber(CurrentMenu, 2), 0);
    }
    if (GetButtonStatus(ButtonNumber(CurrentMenu, 3)) == 1)
    {
      SetButtonStatus(ButtonNumber(CurrentMenu, 3), 1);
    }
    else
    {
      SetButtonStatus(ButtonNumber(CurrentMenu, 3), 0);
    }
  }
}


void Define_Menu3()  // VNA Settings
{
  int button = 0;

  button = CreateButton(3, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(3, 1);
  AddButtonStatus(button, "Set-up^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(3, 2);
  AddButtonStatus(button, "Centre^Freq", &Blue);

  button = CreateButton(3, 3);
  AddButtonStatus(button, "Freq^Span", &Blue);

  button = CreateButton(3, 4);
  AddButtonStatus(button, "Sample^Points", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(3, 5);
  AddButtonStatus(button, "Output^Level", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(3, 6);
  AddButtonStatus(button, "Input^Gain", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(3, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(3, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Define_Menu4()  // System 
{
  int button = 0;

  button = CreateButton(4, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(4, 1);
  AddButtonStatus(button, "System^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(4, 2);
  AddButtonStatus(button, "Snap^Viewer", &Blue);
  AddButtonStatus(button, " ", &Green);

  //button = CreateButton(4, 3);
  //AddButtonStatus(button, "Exit to^Pwr Meter", &Blue);
  //AddButtonStatus(button, " ", &Black);

  //button = CreateButton(4, 4);
  //AddButtonStatus(button, "Shutdown^System", &Blue);
  //AddButtonStatus(button, " ", &Green);

  button = CreateButton(4, 5);
  AddButtonStatus(button, "Re-start^App", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(4, 6);
  AddButtonStatus(button, "Shutdown^System", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(4, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(4, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Define_Menu5()  // VNA Source
{
  int button = 0;

  button = CreateButton(5, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(5, 1);
  AddButtonStatus(button, "Source^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(5, 2);
  AddButtonStatus(button, "LimeSDR", &Blue);
  AddButtonStatus(button, "LimeSDR", &Blue);

  //button = CreateButton(5, 3);
  //AddButtonStatus(button, "XY^Display", &Blue);
  //AddButtonStatus(button, "XY^Display", &Green);

  //button = CreateButton(5, 4);
  //AddButtonStatus(button, "Y Plot", &Blue);
  //AddButtonStatus(button, "Y Plot", &Green);

  //button = CreateButton(5, 5);
  //AddButtonStatus(button, " ", &Blue);
  //AddButtonStatus(button, " ", &Green);

  //button = CreateButton(5, 6);
  //AddButtonStatus(button, " ", &Blue);
  //AddButtonStatus(button, " ", &Green);

  button = CreateButton(5, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(5, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Start_Highlights_Menu5()
{
  printf("Entered start highlights 5\n");
  if (strcmp(Source, "lime") == 0)
  {
    SetButtonStatus(ButtonNumber(CurrentMenu, 2), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(CurrentMenu, 2), 0);
  }
}


void Define_Menu6()                                  // VNA Freq Menu
{
  int button = 0;

  button = CreateButton(6, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(6, 1);
  AddButtonStatus(button, "Centre^Freq", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(6, 2);
  AddButtonStatus(button, "Keyboard", &Blue);

  button = CreateButton(6, 3);
  AddButtonStatus(button, "145 MHz", &Blue);
  AddButtonStatus(button, "145 MHz", &Green);

  button = CreateButton(6, 4);
  AddButtonStatus(button, "435 MHz", &Blue);
  AddButtonStatus(button, "435 MHz", &Green);

  button = CreateButton(6, 5);
  AddButtonStatus(button, "1250 MHz", &Blue);
  AddButtonStatus(button, "1250 MHz", &Green);

  button = CreateButton(6, 6);
  AddButtonStatus(button, "2400 MHz", &Blue);
  AddButtonStatus(button, "2400 MHz", &Green);

  button = CreateButton(6, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);

  button = CreateButton(6, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Start_Highlights_Menu6()
{
  if (centrefreq == 145000)
  {
    SetButtonStatus(ButtonNumber(6, 3), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(6, 3), 0);
  }
  if (centrefreq == 435000)
  {
    SetButtonStatus(ButtonNumber(6, 4), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(6, 4), 0);
  }
  if (centrefreq == 1250000)
  {
    SetButtonStatus(ButtonNumber(6, 5), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(6, 5), 0);
  }
  if (centrefreq == 2400000)
  {
    SetButtonStatus(ButtonNumber(6, 6), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(6, 6), 0);
  }
}


void Define_Menu7()  // VNA Scan Width
{
  int button = 0;

  button = CreateButton(7, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(7, 1);
  AddButtonStatus(button, "Scan Width^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(7, 2);
  AddButtonStatus(button, "Keyboard^      ", &Blue);

  button = CreateButton(7, 3);
  AddButtonStatus(button, "10 MHz", &Blue);
  AddButtonStatus(button, "10 MHz", &Green);

  button = CreateButton(7, 4);
  AddButtonStatus(button, "20 MHz", &Blue);
  AddButtonStatus(button, "20 MHz", &Green);

  button = CreateButton(7, 5);
  AddButtonStatus(button, "50 MHz", &Blue);
  AddButtonStatus(button, "50 MHz", &Green);

  button = CreateButton(7, 6);
  AddButtonStatus(button, "100 MHz", &Blue);
  AddButtonStatus(button, "100 MHz", &Green);

  button = CreateButton(7, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(7, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Start_Highlights_Menu7()
{
  char DisplayText[63] = "Keyboard^";
  float ParamAsFloat;
  if ((freqspan != 10000) && (freqspan != 20000)
   && (freqspan != 50000) && (freqspan != 100000))  // Not a preset value
  {
    ParamAsFloat = (float)freqspan / 1000.0;
    snprintf(DisplayText, 63, "Keyboard^%5.1f MHz", ParamAsFloat);
    AmendButtonStatus(ButtonNumber(7, 2), 0, DisplayText, &Blue);
  }
  else
  {
    AmendButtonStatus(ButtonNumber(7, 2), 0, "Keyboard^      ", &Blue);
  }

  if (freqspan == 10000)
  {
    SetButtonStatus(ButtonNumber(7, 3), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(7, 3), 0);
  }
  if (freqspan == 20000)
  {
    SetButtonStatus(ButtonNumber(7, 4), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(7, 4), 0);
  }
  if (freqspan == 50000)
  {
    SetButtonStatus(ButtonNumber(7, 5), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(7, 5), 0);
  }
  if (freqspan == 100000)
  {
    SetButtonStatus(ButtonNumber(7, 6), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(7, 6), 0);
  }
}


void Define_Menu8()  // VNA Plot Points
{
  int button = 0;

  button = CreateButton(8, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(8, 1);
  AddButtonStatus(button, "Plot Points^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(8, 2);
  AddButtonStatus(button, "500", &Blue);
  AddButtonStatus(button, "500", &Green);

  button = CreateButton(8, 3);
  AddButtonStatus(button, "250", &Blue);
  AddButtonStatus(button, "250", &Green);

  button = CreateButton(8, 4);
  AddButtonStatus(button, "100", &Blue);
  AddButtonStatus(button, "100", &Green);

  button = CreateButton(8, 5);
  AddButtonStatus(button, "50", &Blue);
  AddButtonStatus(button, "50", &Green);

  button = CreateButton(8, 6);
  AddButtonStatus(button, "20", &Blue);
  AddButtonStatus(button, "20", &Green);

  button = CreateButton(8, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(8, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Start_Highlights_Menu8()
{
  if (points == 500)
  {
    SetButtonStatus(ButtonNumber(8, 2), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(8, 2), 0);
  }
  if (points == 250)
  {
    SetButtonStatus(ButtonNumber(8, 3), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(8, 3), 0);
  }
  if (points == 100)
  {
    SetButtonStatus(ButtonNumber(8, 4), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(8, 4), 0);
  }
  if (points == 50)
  {
    SetButtonStatus(ButtonNumber(8, 5), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(8, 5), 0);
  }
  if (points == 20)
  {
    SetButtonStatus(ButtonNumber(8, 6), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(8, 6), 0);
  }
}


void Define_Menu9()  // VNA Sensor
{
  int button = 0;

  button = CreateButton(9, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(9, 1);
  AddButtonStatus(button, "Sensor^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(9, 2);
  AddButtonStatus(button, "AD8318 3v", &Blue);
  AddButtonStatus(button, "AD8318 3v", &Green);

  button = CreateButton(9, 3);
  AddButtonStatus(button, "AD8318 5v", &Blue);
  AddButtonStatus(button, "AD8318 5v", &Green);

  button = CreateButton(9, 4);
  AddButtonStatus(button, "AD8318 KLP", &Blue);
  AddButtonStatus(button, "AD8318 KLP", &Green);

  button = CreateButton(9, 5);
  AddButtonStatus(button, "Bolometer^Sensor", &Blue);
  AddButtonStatus(button, "Bolometer^Sensor", &Green);

  button = CreateButton(9, 6);
  AddButtonStatus(button, "Raw A-D", &Blue);
  AddButtonStatus(button, "Raw A-D", &Green);

  button = CreateButton(9, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(9, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Start_Highlights_Menu9()
{
  //
}


void Define_Menu10()  // Config Menu
{
  int button = 0;

  button = CreateButton(10, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(10, 1);
  AddButtonStatus(button, "Config^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(10, 2);
  AddButtonStatus(button, "Source", &Blue);

  button = CreateButton(10, 3);
  AddButtonStatus(button, "Sensor", &Blue);

  button = CreateButton(10, 4);
  AddButtonStatus(button, "Normalised^Y Position", &Blue);

  button = CreateButton(10, 5);
  AddButtonStatus(button, "Normalised^Y dB Label", &Blue);
  AddButtonStatus(button, "Voltage", &Green);

  button = CreateButton(10, 6);
  AddButtonStatus(button, "Label", &Blue);

  button = CreateButton(10, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(10, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}

void Define_Menu11()  // Source Level
{
  int button = 0;

  button = CreateButton(11, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(11, 1);
  AddButtonStatus(button, "OP Level^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(11, 2);
  AddButtonStatus(button, "LimeSDR", &Blue);

  button = CreateButton(11, 3);
  AddButtonStatus(button, "Pluto", &Blue);

  //button = CreateButton(11, 4);
  //AddButtonStatus(button, "Range", &Blue);
  //AddButtonStatus(button, " ", &Green);

  //button = CreateButton(11, 5);
  //AddButtonStatus(button, "Voltage", &Blue);
  //AddButtonStatus(button, "Voltage", &Green);

  //button = CreateButton(11, 6);
  //AddButtonStatus(button, "Raw A-D", &Blue);
  //AddButtonStatus(button, "Raw A-D", &Green);

  button = CreateButton(11, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(11, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Define_Menu12()  // Input Gain Level
{
  int button = 0;

  button = CreateButton(12, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(12, 1);
  AddButtonStatus(button, "Input Gain^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(12, 2);
  AddButtonStatus(button, "LimeSDR", &Blue);

  button = CreateButton(12, 3);
  AddButtonStatus(button, "Pluto", &Blue);

  //button = CreateButton(12, 4);
  //AddButtonStatus(button, "Range", &Blue);
  //AddButtonStatus(button, " ", &Green);

  //button = CreateButton(12, 5);
  //AddButtonStatus(button, "Voltage", &Blue);
  //AddButtonStatus(button, "Voltage", &Green);

  //button = CreateButton(12, 6);
  //AddButtonStatus(button, "Raw A-D", &Blue);
  //AddButtonStatus(button, "Raw A-D", &Green);

  button = CreateButton(12, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(12, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Define_Menu13()  // Mode
{
  int button = 0;

  button = CreateButton(13, 0);
  AddButtonStatus(button, "Capture^Snap", &DGrey);
  AddButtonStatus(button, " ", &Black);

  button = CreateButton(13, 1);
  AddButtonStatus(button, "Mode^Menu", &Black);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(13, 2);
  AddButtonStatus(button, "Gain", &Blue);
  AddButtonStatus(button, "Gain", &Green);

  button = CreateButton(13, 3);
  AddButtonStatus(button, "Phase", &Blue);
  AddButtonStatus(button, "Phase", &Green);

  button = CreateButton(13, 4);
  AddButtonStatus(button, "Smith^Chart", &Blue);
  AddButtonStatus(button, "Smith^Chart", &Green);

  button = CreateButton(13, 5);
  AddButtonStatus(button, "Normalise", &Blue);
  AddButtonStatus(button, "Normalised", &Green);
  AddButtonStatus(button, "Normalising", &Red);

  //button = CreateButton(13, 6);
  //AddButtonStatus(button, "Raw A-D", &Blue);
  //AddButtonStatus(button, "Raw A-D", &Green);

  button = CreateButton(13, 7);
  AddButtonStatus(button, "Return to^Main Menu", &Blue);
  AddButtonStatus(button, " ", &Green);

  button = CreateButton(13, 8);
  AddButtonStatus(button, "Freeze", &Blue);
  AddButtonStatus(button, "Unfreeze", &Green);
}


void Start_Highlights_Menu13()
{
  if (strcmp(Mode, "gain") == 0)
  {
    SetButtonStatus(ButtonNumber(13, 2), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(13, 2), 0);
  }
  if (strcmp(Mode, "phase") == 0)
  {
    SetButtonStatus(ButtonNumber(13, 3), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(13, 3), 0);
  }
  if (strcmp(Mode, "smith") == 0)
  {
    SetButtonStatus(ButtonNumber(13, 4), 1);
  }
  else
  {
    SetButtonStatus(ButtonNumber(13, 4), 0);
  }

  if (normalised == false)
  {
    SetButtonStatus(ButtonNumber(13, 5), 0);
  }
  else
  {
    SetButtonStatus(ButtonNumber(13, 5), 1);
  }
  if (normalising == true)  // overide normalise/normalised with normalising
  {
    SetButtonStatus(ButtonNumber(13, 5), 2);
  }
}


void Define_Menu41()
{
  int button;

  button = CreateButton(41, 0);
  AddButtonStatus(button, "SPACE", &Blue);
  AddButtonStatus(button, "SPACE", &LBlue);
  AddButtonStatus(button, "SPACE", &Blue);
  AddButtonStatus(button, "SPACE", &LBlue);
  //button = CreateButton(41, 1);
  //AddButtonStatus(button, "X", &Blue);
  //AddButtonStatus(button, "X", &LBlue);
  button = CreateButton(41, 2);
  AddButtonStatus(button, "<", &Blue);
  AddButtonStatus(button, "<", &LBlue);
  AddButtonStatus(button, "<", &Blue);
  AddButtonStatus(button, "<", &LBlue);
  button = CreateButton(41, 3);
  AddButtonStatus(button, ">", &Blue);
  AddButtonStatus(button, ">", &LBlue);
  AddButtonStatus(button, ">", &Blue);
  AddButtonStatus(button, ">", &LBlue);
  button = CreateButton(41, 4);
  AddButtonStatus(button, "-", &Blue);
  AddButtonStatus(button, "-", &LBlue);
  AddButtonStatus(button, "_", &Blue);
  AddButtonStatus(button, "_", &LBlue);
  button = CreateButton(41, 5);
  AddButtonStatus(button, "Clear", &Blue);
  AddButtonStatus(button, "Clear", &LBlue);
  AddButtonStatus(button, "Clear", &Blue);
  AddButtonStatus(button, "Clear", &LBlue);
  button = CreateButton(41, 6);
  AddButtonStatus(button, "^", &LBlue);
  AddButtonStatus(button, "^", &Blue);
  AddButtonStatus(button, "^", &Blue);
  AddButtonStatus(button, "^", &LBlue);
  button = CreateButton(41, 7);
  AddButtonStatus(button, "^", &LBlue);
  AddButtonStatus(button, "^", &Blue);
  AddButtonStatus(button, "^", &Blue);
  AddButtonStatus(button, "^", &LBlue);
  button = CreateButton(41, 8);
  AddButtonStatus(button, "Enter", &Blue);
  AddButtonStatus(button, "Enter", &LBlue);
  AddButtonStatus(button, "Enter", &Blue);
  AddButtonStatus(button, "Enter", &LBlue);
  button = CreateButton(41, 9);
  AddButtonStatus(button, "<=", &Blue);
  AddButtonStatus(button, "<=", &LBlue);
  AddButtonStatus(button, "<=", &Blue);
  AddButtonStatus(button, "<=", &LBlue);
  button = CreateButton(41, 10);
  AddButtonStatus(button, "Z", &Blue);
  AddButtonStatus(button, "Z", &LBlue);
  AddButtonStatus(button, "z", &Blue);
  AddButtonStatus(button, "z", &LBlue);
  button = CreateButton(41, 11);
  AddButtonStatus(button, "X", &Blue);
  AddButtonStatus(button, "X", &LBlue);
  AddButtonStatus(button, "x", &Blue);
  AddButtonStatus(button, "x", &LBlue);
  button = CreateButton(41, 12);
  AddButtonStatus(button, "C", &Blue);
  AddButtonStatus(button, "C", &LBlue);
  AddButtonStatus(button, "c", &Blue);
  AddButtonStatus(button, "c", &LBlue);
  button = CreateButton(41, 13);
  AddButtonStatus(button, "V", &Blue);
  AddButtonStatus(button, "V", &LBlue);
  AddButtonStatus(button, "v", &Blue);
  AddButtonStatus(button, "v", &LBlue);
  button = CreateButton(41, 14);
  AddButtonStatus(button, "B", &Blue);
  AddButtonStatus(button, "B", &LBlue);
  AddButtonStatus(button, "b", &Blue);
  AddButtonStatus(button, "b", &LBlue);
  button = CreateButton(41, 15);
  AddButtonStatus(button, "N", &Blue);
  AddButtonStatus(button, "N", &LBlue);
  AddButtonStatus(button, "n", &Blue);
  AddButtonStatus(button, "n", &LBlue);
  button = CreateButton(41, 16);
  AddButtonStatus(button, "M", &Blue);
  AddButtonStatus(button, "M", &LBlue);
  AddButtonStatus(button, "m", &Blue);
  AddButtonStatus(button, "m", &LBlue);
  button = CreateButton(41, 17);
  AddButtonStatus(button, ",", &Blue);
  AddButtonStatus(button, ",", &LBlue);
  AddButtonStatus(button, "!", &Blue);
  AddButtonStatus(button, "!", &LBlue);
  button = CreateButton(41, 18);
  AddButtonStatus(button, ".", &Blue);
  AddButtonStatus(button, ".", &LBlue);
  AddButtonStatus(button, ".", &Blue);
  AddButtonStatus(button, ".", &LBlue);
  button = CreateButton(41, 19);
  AddButtonStatus(button, "/", &Blue);
  AddButtonStatus(button, "/", &LBlue);
  AddButtonStatus(button, "?", &Blue);
  AddButtonStatus(button, "?", &LBlue);
  button = CreateButton(41, 20);
  AddButtonStatus(button, "A", &Blue);
  AddButtonStatus(button, "A", &LBlue);
  AddButtonStatus(button, "a", &Blue);
  AddButtonStatus(button, "a", &LBlue);
  button = CreateButton(41, 21);
  AddButtonStatus(button, "S", &Blue);
  AddButtonStatus(button, "S", &LBlue);
  AddButtonStatus(button, "s", &Blue);
  AddButtonStatus(button, "s", &LBlue);
  button = CreateButton(41, 22);
  AddButtonStatus(button, "D", &Blue);
  AddButtonStatus(button, "D", &LBlue);
  AddButtonStatus(button, "d", &Blue);
  AddButtonStatus(button, "d", &LBlue);
  button = CreateButton(41, 23);
  AddButtonStatus(button, "F", &Blue);
  AddButtonStatus(button, "F", &LBlue);
  AddButtonStatus(button, "f", &Blue);
  AddButtonStatus(button, "f", &LBlue);
  button = CreateButton(41, 24);
  AddButtonStatus(button, "G", &Blue);
  AddButtonStatus(button, "G", &LBlue);
  AddButtonStatus(button, "g", &Blue);
  AddButtonStatus(button, "g", &LBlue);
  button = CreateButton(41, 25);
  AddButtonStatus(button, "H", &Blue);
  AddButtonStatus(button, "H", &LBlue);
  AddButtonStatus(button, "h", &Blue);
  AddButtonStatus(button, "h", &LBlue);
  button = CreateButton(41, 26);
  AddButtonStatus(button, "J", &Blue);
  AddButtonStatus(button, "J", &LBlue);
  AddButtonStatus(button, "j", &Blue);
  AddButtonStatus(button, "j", &LBlue);
  button = CreateButton(41, 27);
  AddButtonStatus(button, "K", &Blue);
  AddButtonStatus(button, "K", &LBlue);
  AddButtonStatus(button, "k", &Blue);
  AddButtonStatus(button, "k", &LBlue);
  button = CreateButton(41, 28);
  AddButtonStatus(button, "L", &Blue);
  AddButtonStatus(button, "L", &LBlue);
  AddButtonStatus(button, "l", &Blue);
  AddButtonStatus(button, "l", &LBlue);
  //button = CreateButton(41, 29);
  //AddButtonStatus(button, "/", &Blue);
  //AddButtonStatus(button, "/", &LBlue);
  button = CreateButton(41, 30);
  AddButtonStatus(button, "Q", &Blue);
  AddButtonStatus(button, "Q", &LBlue);
  AddButtonStatus(button, "q", &Blue);
  AddButtonStatus(button, "q", &LBlue);
  button = CreateButton(41, 31);
  AddButtonStatus(button, "W", &Blue);
  AddButtonStatus(button, "W", &LBlue);
  AddButtonStatus(button, "w", &Blue);
  AddButtonStatus(button, "w", &LBlue);
  button = CreateButton(41, 32);
  AddButtonStatus(button, "E", &Blue);
  AddButtonStatus(button, "E", &LBlue);
  AddButtonStatus(button, "e", &Blue);
  AddButtonStatus(button, "e", &LBlue);
  button = CreateButton(41, 33);
  AddButtonStatus(button, "R", &Blue);
  AddButtonStatus(button, "R", &LBlue);
  AddButtonStatus(button, "r", &Blue);
  AddButtonStatus(button, "r", &LBlue);
  button = CreateButton(41, 34);
  AddButtonStatus(button, "T", &Blue);
  AddButtonStatus(button, "T", &LBlue);
  AddButtonStatus(button, "t", &Blue);
  AddButtonStatus(button, "t", &LBlue);
  button = CreateButton(41, 35);
  AddButtonStatus(button, "Y", &Blue);
  AddButtonStatus(button, "Y", &LBlue);
  AddButtonStatus(button, "y", &Blue);
  AddButtonStatus(button, "y", &LBlue);
  button = CreateButton(41, 36);
  AddButtonStatus(button, "U", &Blue);
  AddButtonStatus(button, "U", &LBlue);
  AddButtonStatus(button, "u", &Blue);
  AddButtonStatus(button, "u", &LBlue);
  button = CreateButton(41, 37);
  AddButtonStatus(button, "I", &Blue);
  AddButtonStatus(button, "I", &LBlue);
  AddButtonStatus(button, "i", &Blue);
  AddButtonStatus(button, "i", &LBlue);
  button = CreateButton(41, 38);
  AddButtonStatus(button, "O", &Blue);
  AddButtonStatus(button, "O", &LBlue);
  AddButtonStatus(button, "o", &Blue);
  AddButtonStatus(button, "o", &LBlue);
  button = CreateButton(41, 39);
  AddButtonStatus(button, "P", &Blue);
  AddButtonStatus(button, "P", &LBlue);
  AddButtonStatus(button, "p", &Blue);
  AddButtonStatus(button, "p", &LBlue);

  button = CreateButton(41, 40);
  AddButtonStatus(button, "1", &Blue);
  AddButtonStatus(button, "1", &LBlue);
  AddButtonStatus(button, "1", &Blue);
  AddButtonStatus(button, "1", &LBlue);
  button = CreateButton(41, 41);
  AddButtonStatus(button, "2", &Blue);
  AddButtonStatus(button, "2", &LBlue);
  AddButtonStatus(button, "2", &Blue);
  AddButtonStatus(button, "2", &LBlue);
  button = CreateButton(41, 42);
  AddButtonStatus(button, "3", &Blue);
  AddButtonStatus(button, "3", &LBlue);
  AddButtonStatus(button, "3", &Blue);
  AddButtonStatus(button, "3", &LBlue);
  button = CreateButton(41, 43);
  AddButtonStatus(button, "4", &Blue);
  AddButtonStatus(button, "4", &LBlue);
  AddButtonStatus(button, "4", &Blue);
  AddButtonStatus(button, "4", &LBlue);
  button = CreateButton(41, 44);
  AddButtonStatus(button, "5", &Blue);
  AddButtonStatus(button, "5", &LBlue);
  AddButtonStatus(button, "5", &Blue);
  AddButtonStatus(button, "5", &LBlue);
  button = CreateButton(41, 45);
  AddButtonStatus(button, "6", &Blue);
  AddButtonStatus(button, "6", &LBlue);
  AddButtonStatus(button, "6", &Blue);
  AddButtonStatus(button, "6", &LBlue);
  button = CreateButton(41, 46);
  AddButtonStatus(button, "7", &Blue);
  AddButtonStatus(button, "7", &LBlue);
  AddButtonStatus(button, "7", &Blue);
  AddButtonStatus(button, "7", &LBlue);
  button = CreateButton(41, 47);
  AddButtonStatus(button, "8", &Blue);
  AddButtonStatus(button, "8", &LBlue);
  AddButtonStatus(button, "8", &Blue);
  AddButtonStatus(button, "8", &LBlue);
  button = CreateButton(41, 48);
  AddButtonStatus(button, "9", &Blue);
  AddButtonStatus(button, "9", &LBlue);
  AddButtonStatus(button, "9", &Blue);
  AddButtonStatus(button, "9", &LBlue);
  button = CreateButton(41, 49);
  AddButtonStatus(button, "0", &Blue);
  AddButtonStatus(button, "0", &LBlue);
  AddButtonStatus(button, "0", &Blue);
  AddButtonStatus(button, "0", &LBlue);
}


/////////////////////////////////////////// APPLICATION DRAWING //////////////////////////////////


void DrawEmptyScreen()
{
  int div = 0;

  clearScreen(0, 0, 0);

  if ((strcmp(Mode, "gain") == 0) || (strcmp(Mode, "phase") == 0))
  {
    HorizLine(100, 70, 500, 255, 255, 255);
    VertLine(100, 70, 400, 255, 255, 255);
    HorizLine(100, 470, 500, 255, 255, 255);
    VertLine(600, 70, 400, 255, 255, 255);

    HorizLine(101, 120, 499, 63, 63, 63);
    HorizLine(101, 170, 499, 63, 63, 63);
    HorizLine(101, 220, 499, 63, 63, 63);
    HorizLine(101, 270, 499, 63, 63, 63);
    HorizLine(101, 320, 499, 63, 63, 63);
    HorizLine(101, 370, 499, 63, 63, 63);
    HorizLine(101, 420, 499, 63, 63, 63);

    VertLine(150, 71, 399, 63, 63, 63);
    VertLine(200, 71, 399, 63, 63, 63);
    VertLine(250, 71, 399, 63, 63, 63);
    VertLine(300, 71, 399, 63, 63, 63);
    VertLine(350, 71, 399, 63, 63, 63);
    VertLine(400, 71, 399, 63, 63, 63);
    VertLine(450, 71, 399, 63, 63, 63);
    VertLine(500, 71, 399, 63, 63, 63);
    VertLine(550, 71, 399, 63, 63, 63);

    for(div = 0; div < 10; div++)
    {
      VertLine(100 + div * 50 + 10, 265, 10, 63, 63, 63);
      VertLine(100 + div * 50 + 20, 265, 10, 63, 63, 63);
      VertLine(100 + div * 50 + 30, 265, 10, 63, 63, 63);
      VertLine(100 + div * 50 + 40, 265, 10, 63, 63, 63);
    }

    for(div = 0; div < 8; div++)
    {
      HorizLine(345, 70 + div * 50 + 10, 10, 63, 63, 63);
      HorizLine(345, 70 + div * 50 + 20, 10, 63, 63, 63);
      HorizLine(345, 70 + div * 50 + 30, 10, 63, 63, 63);
      HorizLine(345, 70 + div * 50 + 40, 10, 63, 63, 63);
    }
  }
  if (strcmp(Mode, "smith") == 0)
  {
    DrawCircle(350, 270, 200, 255, 255, 255);
    //DrawCircle(450, 270, 100, 255, 255, 255);  // only required when phase is calibrated
    // HorizLine(150, 270, 400, 255, 255, 255);

    // Centre Cross
    HorizLine(340, 270, 20, 255, 255, 255);
    VertLine (350, 260, 20, 255, 255, 255);

    // Reset previous chart  so that it does not do a random erase
    for (int p = 0; p < 500; p++)
    {
      previous_smith_x[p] = 101;
      previous_smith_y[p] = 71;
    }

    // Set flag so that erase does not happen on first paint
    first_smith = true;
  }
}


void DrawYaxisLabels()
{
  const font_t *font_ptr = &font_dejavu_sans_18;   // 18pt
  int i;
  char caption[63];

  // Clear the previous scale first
  rectangle(0, 63, 100, 417, 0, 0, 0);

  // Draw labels for gain
  if (strcmp(Mode, "gain") == 0)
  {
    if (normalised == true)
    {
      for (i = 0; i <= 8; i++)
      {
        snprintf(caption, 15, "%d dB", ((i) * -10) - normlevel + normlabel);
        Text(10, 462 - (50 * i), caption, font_ptr, 0, 0, 0, 255, 255, 255);
      }
    }
    else
    {
      for (i = 0; i <= 8; i++)
      {
        snprintf(caption, 15, "%d dB", ((i) * -10) - atten);
        Text(10, 462 - (50 * i), caption, font_ptr, 0, 0, 0, 255, 255, 255);
      }
    }
  }

  // Draw labels for phase
  if (strcmp(Mode, "phase") == 0)
  {
    for (i = 1; i <= 7; i++)
    {
      snprintf(caption, 15, "%d ", ((i) * -50) + 200);
      Text(10, 462 - (50 * i), caption, font_ptr, 0, 0, 0, 255, 255, 255);
    }
  }
  // Draw labels for smith
  if (strcmp(Mode, "smith") == 0)
  {
    //
  }
}


void DrawSettings()
{
  const font_t *font_ptr = &font_dejavu_sans_18;   // 18pt
  char DisplayText[63];
  float ParamAsFloat;
  int line1y = 45;
  int titley = 5;

  startfreq = centrefreq - freqspan / 2;
  stopfreq = centrefreq + freqspan / 2;


  // Clear the previous text first
  rectangle(100, 0, 505, 69, 0, 0, 0);

  // Write the Span
  snprintf(DisplayText, 63, "Span %5.1f MHz", (float)freqspan / 1000);
  Text(100, line1y, DisplayText, font_ptr, 0, 0, 0, 255, 255, 255);

  // Write the centre frequency
  if ((centrefreq >= 0) && (centrefreq < 10000000))  // valid and less than 10 GHz
  {
    ParamAsFloat = (float)centrefreq / 1000.0;
    snprintf(DisplayText, 63, "Centre %5.1f MHz", ParamAsFloat);
    TextMid(350, line1y, DisplayText, font_ptr, 0, 0, 0, 255, 255, 255);
  }
  else if (centrefreq >= 10000000)                  // valid and greater than 10 GHz
  {
    ParamAsFloat = (float)centrefreq / 1000000.0;
    snprintf(DisplayText, 63, "Centre %5.3f GHz", ParamAsFloat);
    TextMid(350, line1y, DisplayText, font_ptr, 0, 0, 0, 255, 255, 255);
  }

  // Write the Gain
  snprintf(DisplayText, 63, "TX Gain %d%%", LimeGain);
  Text(480, line1y, DisplayText, font_ptr, 0, 0, 0, 255, 255, 255);

  if (strcmp(PlotTitle, "-") != 0)
  {
    TextMid(350, titley, PlotTitle, &font_dejavu_sans_22, 0, 0, 0, 255, 255, 255);
  }
}


void DrawTrace(int xoffset, int prev2, int prev1, int current)
{
  int xpos;
  int previousStep;
  int thisStep;
  int column[401];
  int ypos;
  int ypospix;  // ypos corrected for pixel map  
  int ymax;     // inclusive upper limit of this plot
  int ymin;     // inclusive lower limit of this plot

  for (ypos = 0; ypos < 401; ypos++)
  {
    column[ypos] = 0;
  }

  xpos = 99 + xoffset;  // we are going to draw the column before the current one

  previousStep = prev1 - prev2;  // positive is going up, ie below prev1
  thisStep = current - prev1; //    positive is going up, ie above prev1

  // Calculate contribution from previous2:

  if (previousStep == 0)
  {
    column[prev1] = 255;
    ymax = prev1;
    ymin = prev1;
  }
   else if (previousStep > 0)  // prev1 higher than prev2
  {
    for (ypos = prev2; ypos < prev1; ypos++)
    {
      column[ypos] = (255 * (ypos - prev2)) / previousStep;
    }
    ymax = prev1;
    ymin = prev2;
  }
  else // previousStep < 0  // prev2 lower than prev1
  {
    for (ypos = prev2; ypos > prev1; ypos--)
    {
      column[ypos] = (255 * (ypos - prev2 )) / previousStep;
    }
    ymax = prev2;
    ymin = prev1;
  }

  // Calculate contribution from current reading:

  if (thisStep == 0)
  {
    column[prev1] = 255;
  }
   else if (thisStep > 0)
  {
    for (ypos = prev1; ypos < current; ypos++)
    {
      column[ypos] = ((255 * (current - ypos)) / thisStep) + column[ypos];
    }
  }
  else // thisStep < 0
  {
    for (ypos = prev1; ypos > current; ypos--)
    {
      column[ypos] = ((255 * (current - ypos )) / thisStep) + column[ypos];
    }
  }

  if (current > ymax)  // Decide the highest extent of the trace
  {
    ymax = current;
  }
  if (current < ymin)  // Decide the lowest extent of the trace
  {
    ymin = current;
  }

  if (column[ypos] > 255)  // Limit the max brightness of the trace to 255
  {
    column[ypos] = 255;
  }

  // Draw the trace in the column

  for (ypos = ymin; ypos <= ymax; ypos++)
  {
    ypospix = ypos + 70;

    if (normalising != true)  // Draw in yellow by default
    {
      setPixel(xpos, ypospix, column[ypos], column[ypos], 0);
    }
    else                      // Draw in mauve when normalising
    {
      setPixel(xpos, ypospix, column[ypos], 0, column[ypos]);
    }

  }

  // Draw the background and grid (except in the active trace) to erase the previous scan

  if (xpos % 50 == 0)  // vertical int graticule
  {
    for(ypos = 1; ypos < ymin; ypos++)
    {
      //setPixel(xpos, 479 - (70 + ypos), 64, 64, 64);
      setPixel(xpos, ypos + 70, 64, 64, 64);
    }
    for(ypos = 399; ypos > ymax; ypos--)
    {
      //setPixel(xpos, 479 - (70 + ypos), 64, 64, 64);
      setPixel(xpos, ypos + 70, 64, 64, 64);
    }
  }
  else if ((xpos > 344) && (xpos < 356))  // centre vertical graticule marks
  {
    for(ypos = 1; ypos < ymin; ypos++)
    {
      //ypospix = 409 - ypos;  // 409 = 479 - 70
      ypospix = ypos + 70;

      if (ypos % 10 == 0)  // tick mark
      {
        setPixel(xpos, ypospix, 64, 64, 64);
      }
      else
      {
        setPixel(xpos, ypospix, 0, 0, 0);
      }
    }
    for(ypos = 399; ypos > ymax; ypos--)
    {
      //ypospix = 409 - ypos;  // 409 = 479 - 70
      ypospix = ypos + 70;

      if (ypos % 10 == 0)  // tick mark
      {
        setPixel(xpos, ypospix, 64, 64, 64);
      }
      else
      {
        setPixel(xpos, ypospix, 0, 0, 0);
      }
    }
  }
  else  // horizontal graticule and open space
  {
    for(ypos = 1; ypos < ymin; ypos++)  // below the trace
    {
      //ypospix = 409 - ypos;  // 409 = 479 - 70
      ypospix = ypos + 70;

      if (ypos % 50 == 0)  // graticule line
      {
        setPixel(xpos, ypospix, 64, 64, 64);
      }
      else
      {
        setPixel(xpos, ypospix, 0, 0, 0);
      }
      if ((xpos % 10 == 0) && (ypos > 195) && (ypos < 205)) // tick mark on x axis
      {
        setPixel(xpos, ypospix, 64, 64, 64);
      }
    }
    for(ypos = 399; ypos > ymax; ypos--)  // above the trace
    {
      //ypospix = 409 - ypos;  // 409 = 479 - 70
      ypospix = ypos + 70;

      if (ypos % 50 == 0)  // graticule line
      {
        setPixel(xpos, ypospix, 64, 64, 64);
      }
      else
      {
        setPixel(xpos, ypospix, 0, 0, 0);
      }
      if ((xpos % 10 == 0) && (ypos > 195) && (ypos < 205)) // tick mark on x axis
      {
        setPixel(xpos, ypospix, 64, 64, 64);
      }
    }
  }

  // Draw the markers

  if (markeron == true)
  {
    MarkerGrn(markerx, xpos, markery);
  }
}


void DrawMarkerX(uint8_t r, uint8_t g, uint8_t b)
{
  // Erase the previous smith chart marker X
  DrawAALine(previoussmithmarkerx - 4, previoussmithmarkery - 4, previoussmithmarkerx + 4, previoussmithmarkery + 4, 0, 0, 0, 0, 0, 0);
  DrawAALine(previoussmithmarkerx - 4, previoussmithmarkery + 4, previoussmithmarkerx + 4, previoussmithmarkery - 4, 0, 0, 0, 0, 0, 0);

  // Draw the new smith chart marker X
  DrawAALine(smithmarkerx - 4, smithmarkery - 4, smithmarkerx + 4, smithmarkery + 4, 0, 0, 0, r, g, b);
  DrawAALine(smithmarkerx - 4, smithmarkery + 4, smithmarkerx + 4, smithmarkery - 4, 0, 0, 0, r, g, b);

  // Set previous for next time
  previoussmithmarkerx = smithmarkerx;
  previoussmithmarkery = smithmarkery;
}


void DrawCircle(int xoffset, int yoffset, int radius, uint8_t r, uint8_t g, uint8_t b)
{
  // Draws a circle
  float x;
  float y;
  int previous_x;       // Left most position of arc
  int previous_y;       // 1 pixel below left-most position of arc
  float current_sin;
  float current_cos;
  float arc_angle;
  int arc_deflection;
  float contrast;
  uint8_t contrast_r;
  uint8_t contrast_g;
  uint8_t contrast_b;

  previous_x = xoffset + radius;
  previous_y = yoffset - 1;

  for (arc_deflection = 0; arc_deflection < 3600; arc_deflection++)
  {
    arc_angle = (float)(arc_deflection) * 2 *M_PI / 3600.0;
    current_sin = sin(arc_angle);
    current_cos = cos(arc_angle);

    x = xoffset + radius * current_cos;
    y = yoffset + radius * current_sin;

    //printf("arc_deflection = %d, x = %d, y = %d\n", arc_deflection, (int)x, (int)y);

    if ((arc_deflection >= 3150) || (arc_deflection < 450))
    {

      if ((y - (float)previous_y) >= 1.0)  // new pixel pair required
      {
        // Work out contrast for left pixel and paint
        contrast = (1 - (x - truncf(x)));
        contrast_r = (uint8_t)(contrast * (float)r);
        contrast_g = (uint8_t)(contrast * (float)g);
        contrast_b = (uint8_t)(contrast * (float)b);
        setPixel((int)x - 1, (int)y, contrast_r, contrast_g, contrast_b);

        // work out contrast for right pixel and paint
        contrast = (x - truncf(x));
        contrast_r = (uint8_t)(contrast * (float)r);
        contrast_g = (uint8_t)(contrast * (float)g);
        contrast_b = (uint8_t)(contrast * (float)b);
        setPixel((int)x, (int)y, contrast_r, contrast_g, contrast_b);

        previous_y = previous_y + 1;
        previous_x = x;
      }
    }

    if ((arc_deflection >= 450) && (arc_deflection < 1350))
    {
      if ((x - (float)previous_x) <= 1.0)  // new pixel pair required
      {
        // work out contrast for lower pixel and paint
        contrast = (1 - (y - truncf(y)));
        contrast_r = (uint8_t)(contrast * (float)r);
        contrast_g = (uint8_t)(contrast * (float)g);
        contrast_b = (uint8_t)(contrast * (float)b);
        setPixel((int)x, (int)y - 1, contrast_r, contrast_g, contrast_b);

        // Work out contrast for upper pixel and paint
        contrast = (y - truncf(y));
        contrast_r = (uint8_t)(contrast * (float)r);
        contrast_g = (uint8_t)(contrast * (float)g);
        contrast_b = (uint8_t)(contrast * (float)b);
        setPixel((int)x, (int)y, contrast_r, contrast_g, contrast_b);

        previous_x = previous_x - 1;
        previous_y = y;
      }
    }

    if ((arc_deflection >= 1350) && (arc_deflection < 2250))
    {
      if ((y - (float)previous_y) <= -1.0)  // new pixel pair required
      {

        // Work out contrast for left pixel and paint
        contrast = (1 - (x - truncf(x)));
        contrast_r = (uint8_t)(contrast * (float)r);
        contrast_g = (uint8_t)(contrast * (float)g);
        contrast_b = (uint8_t)(contrast * (float)b);
        setPixel((int)x - 1, (int)y, contrast_r, contrast_g, contrast_b);

        // work out contrast for right pixel and paint
        contrast = (x - truncf(x));
        contrast_r = (uint8_t)(contrast * (float)r);
        contrast_g = (uint8_t)(contrast * (float)g);
        contrast_b = (uint8_t)(contrast * (float)b);
        setPixel((int)x, (int)y, contrast_r, contrast_g, contrast_b);

        previous_y = previous_y - 1;
        previous_x = x;
      }
    }

    if ((arc_deflection >= 2250) && (arc_deflection < 3150))
    {
      if ((x - (float)previous_x) >= 1.0)  // new pixel pair required
      {
        // Work out contrast for upper pixel and paint
        contrast = (y - truncf(y));
        contrast_r = (uint8_t)(contrast * (float)r);
        contrast_g = (uint8_t)(contrast * (float)g);
        contrast_b = (uint8_t)(contrast * (float)b);
        setPixel((int)x, (int)y, contrast_r, contrast_g, contrast_b);

        // work out contrast for lower pixel and paint
        contrast = (1 - (y - truncf(y)));
        contrast_r = (uint8_t)(contrast * (float)r);
        contrast_g = (uint8_t)(contrast * (float)g);
        contrast_b = (uint8_t)(contrast * (float)b);
        setPixel((int)x, (int)y - 1, contrast_r, contrast_g, contrast_b);

        previous_x = previous_x + 1;
        previous_y = y;
      }
    }
  }
}


int limit_y(int y_value)
{
  if (y_value < 1)
  {
    return 1;
  }
  if (y_value > 399)
  {
    return 399;
  }
  return y_value;
}


void main_fft_init(void)
{
    for(int i = 0; i < FFT_SIZE; i++)
    {
        /* Hanning */
        hanning_window_const[i] = 0.5 * (1.0 - cos(2*M_PI*(((float)i)/FFT_SIZE)));

        /* Hamming */
        hamming_window_const[i] = 0.54 - (0.46 * cos(2*M_PI*(0.5+((2.0*((float)i/(FFT_SIZE-1))+1.0)/2))));
    }

    /* Set up FFTW */
    fft_in = (fftwf_complex*) fftwf_malloc(sizeof(fftwf_complex) * FFT_SIZE);
    fft_out = (fftwf_complex*) fftwf_malloc(sizeof(fftwf_complex) * FFT_SIZE);
    fft_plan = fftwf_plan_dft_1d(FFT_SIZE, fft_in, fft_out, FFTW_FORWARD, FFTW_PATIENT);
    printf(" "); fftwf_print_plan(fft_plan); printf("\n");
}


static void fft_fftw_close(void)
{
    /* De-init fftw */
    fftwf_free(fft_in);
    fftwf_free(fft_out);
    fftwf_destroy_plan(fft_plan);
    fftwf_forget_wisdom();
}


void *Measure_thread(void *arg)
{
  bool *exit_requested = (bool *)arg;
  int i, offset;
  fftw_complex pt;
  int sample_count = 0;
  //int loopback_count = 0;

  struct timespec ts;

  float average_i = 0.0;
  float average_q = 0.0;
  float average_power;      // linear power
  float average_dB;         // log power
  float scaled_dB;          // in pixels for display
  //float average_voltage;    // scalar (debug only)
  float average_phase;      // degrees scaled -179 to + 180


  //uint64_t last_output = monotonic_ms();

  /* Set pthread timer on .signal to use monotonic clock */
  pthread_condattr_t attr;
  pthread_condattr_init(&attr);
  pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
  pthread_cond_init (&lime_fft_buffer.signal, &attr);
  pthread_condattr_destroy(&attr);

  while((false == *exit_requested))   // Go around once for each Lime input buffer fill?
  {
    /* Lock input buffer */
    pthread_mutex_lock(&lime_fft_buffer.mutex);

    while(lime_fft_buffer.index >= (lime_fft_buffer.size/(FFT_SIZE * sizeof(float) * 2)) && false == *exit_requested)
    {
      /* Set timer for 10ms */
      clock_gettime(CLOCK_MONOTONIC, &ts);
      ts.tv_nsec += 10 * 1000000;

      pthread_cond_timedwait(&lime_fft_buffer.signal, &lime_fft_buffer.mutex, &ts);
    }

    if((*exit_requested))
    {
      break;
    }

    offset = lime_fft_buffer.index * FFT_SIZE * 2;

    // lime_fft_buffer.data is in range -1.0 to + 1.0
 
    for (i = 0; i < FFT_SIZE; i++)
    {
      fft_in[i][0] = (((float*)lime_fft_buffer.data)[offset + (2 * i)    ] + 0.00048828125) * hanning_window_const[i];
      fft_in[i][1] = (((float*)lime_fft_buffer.data)[offset + (2 * i) + 1] + 0.00048828125) * hanning_window_const[i];
    }   
    lime_fft_buffer.index++;

    // Unlock input buffer
    pthread_mutex_unlock(&lime_fft_buffer.mutex);

    // Run FFT
    fftwf_execute(fft_plan);

    i = 320;                                                      // Only bin 320 required for VNA

    // shift and convert to dBFS
    pt[0] = fft_out[i - FFT_SIZE / 2][0] / FFT_SIZE;
    pt[1] = fft_out[i - FFT_SIZE / 2][1] / FFT_SIZE;

    //float voltage[50];   // absolute, to be averaged for debug
    //float power[50];     // absolute, to be averaged for debug

    // Debug
    //float phase[50];     // degrees -180 to + 180 to be averaged
    //float phased;     // degrees -180 to + 180 to be averaged
    //phased = atan2(pt[1], pt[0]) * (180.0 / M_PI);  // phase in degrees
    //printf("%d\n", (int)phased);

    if (read_stream == true)    // Analyse and average 50 samples
    {
      // Calculate each sample for debug
      //power[sample_count] = (pt[0] * pt[0]) + (pt[1] * pt[1]);
      //voltage[sample_count] = sqrt(power[sample_count]);
      //phase[sample_count] = atan2(pt[1], pt[0]) * (180.0 / M_PI);  // phase in degrees
      //printf("Meas %d, power = %f, phase = %f, \n", sample_count, power[sample_count], phase[sample_count]);

      // Average the samples and convert to dB and integer degrees
      if (sample_count >= 50)
      {
        sample_count = 0;
        average_i = 0.0;
        average_q = 0.0;
        average_power = 0.0;      // linear power
        average_dB = 0.0;         // log power
        scaled_dB = 0.0;          // in pixels for display
        //average_voltage = 0.0;  // scalar (debug only)
        average_phase = 0.0;      // degrees scaled -179 to + 180
        scaled_phase = 0.0;       // degrees scaled 21 to + 380

        // Average over 50 readings
        for (int count = 0; count < 50; count++)
        {
          average_i = average_i + pt[0];
          average_q = average_q + pt[1];
        }
        average_i = average_i / 50.0;
        average_q = average_q / 50.0;

        // Calculate the average power (linear)
        average_power = (average_i * average_i) + (average_q * average_q);

        // Now convert to dB
        average_dB = 10.f * log10(average_power + 1.0e-20);

        // Set the scaling and vertical offset
        // 5 pixels per dB.  140 adjusts 0 dBFS to be 0.  baseline shift in dB
        scaled_dB = 5 * ((average_dB - 10) + (float)BaselineShift);
        //printf("scaled_dB %f \n", scaled_dB);

        // Calculate the average voltage for debug
        //average_voltage = sqrt(average_power);

        // Calculate the average phase (scaled -179 to + 180)
        average_phase = atan2(average_q, average_i) * (180.0 / M_PI);

        // Now store values in arrays for (correction and) display

      // Correct for jumping phase

      if (new_sweep == true)
      {
        previous_phase = 200;
        phase_offset = 0;
        new_sweep = false;
      }

      scaled_phase = 200 + (int)(average_phase);  // result 21 to 380


      int test = (scaled_phase + phase_offset) - previous_phase;

      if (test > 359)
      {
        test = test - 360;
      }
      if (test < 0)
      {
        test = test + 360;
      }

      //printf ("initial data = %d initial offset = %d previous_phase = %d test = %d            ", scaled_phase, phase_offset, previous_phase, test);

      if ((test > 44)  && (test < 135))     // 90 increase
      {
        phase_offset = phase_offset - 90;
      }

      if ((test < -44) && (test > -135))   // 90 decrease
      {
        phase_offset = phase_offset + 90;
      }

      if ((test > 134)  && (test < 225))  // 180 increase
      {
      phase_offset = phase_offset - 180;
      }

      if ((test < -134) && (test > -225))  // 180 decrease
      {
        phase_offset = phase_offset + 180;
      }


      if ((test > 224)  && (test < 315))   // 270 increase
      {
        phase_offset = phase_offset - 270;
      }

      if ((test < -224) && (test > -315))  // 270 decrease
      {
        phase_offset = phase_offset + 270;
      }

      // Constrain the phase offset
      if (phase_offset > 359)
      {
        phase_offset = phase_offset - 360;
      }
      if (phase_offset < 0)
      {
        phase_offset = phase_offset + 360;
      }

      // Calculate the correct phase value for display
      scaled_phase = scaled_phase + phase_offset;

      // Constrain the displayed value
      if (scaled_phase > 380)
      {
        scaled_phase = scaled_phase - 360;
      }
      if (scaled_phase < 21)
      {
        scaled_phase = scaled_phase + 360;
      }

      //  Calculate the I and Q vales corrected by phase offset
//printf("pahse_offset %d\n", phase_offset);
      switch (phase_offset)
      {
        case 0:
          display_i = average_i;
          display_q = average_q;
          break;
        case 90:
          display_i = -1.0 * average_q;
          display_q = average_i;
          break;
        case 180:
          display_i = -1.0 * average_i;
          display_q = -1.0 * average_q;
          break;
        case 270:
          display_i = average_q;
          display_q = -1.0 * average_i;
          break;
      }

//printf("i = %f, q = %f\n", display_i, display_q);


      // Set the value to check against next time
      previous_phase = scaled_phase;

      //printf ("final data = %d final offset = %d previous_phase set to %d\n", scaled_data, phase_offset, previous_phase);

      // Pass the required data back to be plotted
      if ((strcmp(Mode, "phase") == 0) || (strcmp(Mode, "smith") == 0))
      { 
        scaled_data = scaled_phase;
      }
      if (strcmp(Mode, "gain") == 0)
      {
        scaled_data = scaled_dB;
      }


        read_stream = false;
      }
      else  // take another sample
      {
        sample_count++;
      }

    }       // End of "If ReadStream = true" code.  If readstream is not true, next FFT is calculated and the results just binned.
  }         // End of fft loop  

  fft_fftw_close();
  printf("fft Thread Closed\n");
  return NULL;
}


void *PanelMonitor_thread(void *arg)
{
  bool *exit_requested = (bool *)arg;
  int previousAtten = 5;

  #define AD_BASE 200
  #define M1_BASE 100
  #define M2_BASE 150

  #define BYTE_TO_BINARY_PATTERN "%c%c%c%c%c%c%c%c"
  #define BYTE_TO_BINARY(byte)  \
    ((byte) & 0x80 ? '1' : '0'), \
    ((byte) & 0x40 ? '1' : '0'), \
    ((byte) & 0x20 ? '1' : '0'), \
    ((byte) & 0x10 ? '1' : '0'), \
    ((byte) & 0x08 ? '1' : '0'), \
    ((byte) & 0x04 ? '1' : '0'), \
    ((byte) & 0x02 ? '1' : '0'), \
    ((byte) & 0x01 ? '1' : '0') 

  int i;

  uint8_t M1A = 0;
  uint8_t M1B = 0;
  uint8_t M2A = 0;
  uint8_t M2B = 0;

  // Set up first MCP23017 for reading front panel switches
  mcp23017Setup (M1_BASE, 0x20);

  // Set pins GPA0 - 6 and GPB0 - 6 as inputs.  GPBA7 and GPB7 are hard wired as outputs
  for (i = 0; i < 7; i++)
  {
    pinMode (M1_BASE + i, INPUT);
    pinMode (M1_BASE + i + 8, INPUT);
  }

  // Set up second MCP23017 for reading front panel switches
  mcp23017Setup (M2_BASE, 0x21);

  // Set pins GPA0 - 6 and GPB0 - 6 as inputs.  GPBA7 and GPB7 are hard wired as outputs
  for (i = 0; i < 7; i++)
  {
    pinMode (M2_BASE + i, INPUT);
    pinMode (M2_BASE + i + 8, INPUT);
  }

  // Read all the parameters and update display
  do
  {
    // Read Multiplexers
    M1A = 0;
    M1B = 0;
    M2A = 0;
    M2B = 0;

    for (i = 6; i >= 0; i--)
    {
      M1A = M1A * 2;
      if (digitalRead (M1_BASE + i) == HIGH)
      {
        M1A = M1A + 1;
      }

      M1B = M1B * 2;
      if (digitalRead (M1_BASE + i + 8) == HIGH)
      {
        M1B = M1B + 1;
      }

      M2A = M2A * 2;
      if (digitalRead (M2_BASE + i) == HIGH)
      {
        M2A = M2A + 1;
      }

      M2B = M2B * 2;
      if (digitalRead (M2_BASE + i + 8) == HIGH)
      {
        M2B = M2B + 1;
      }
    }

    // Extract the Attenuator Setting
    atten = -10 * (int32_t)((M1A & 0x70) >> 4);  // Input 0x00 to 0x70, output 0 to -70 on steps of 10
    if (previousAtten != atten)
    {
      DrawYaxisLabels();
      previousAtten = atten;
    }

    // Extract the mode
    samode = M2A & 0x0F;

    // If sa mode selection is auto, check that mode is valid.  If not, cleanexit to new mode.
    // Make sure that Lime has started first
    if ((samodeauto == true) && (LimeStarted == true))
    {
      switch (samode)
      {
        case 1:
        case 2:
        case 3:
        case 4:
        // case 5:  SDR mode
        case 6:
        case 7:
        case 8:
        case 9:
          cleanexit(170);
          usleep(10000);
          break;
      } 
    }
    usleep(10000);
  }
  while (false == *exit_requested);
  return NULL;
}


static void cleanexit(int calling_exit_code)
{
  app_exit = true;
  LimeOff();
  //usleep(1000000);
  //clearScreen(0, 0, 0);
  usleep(100000);
  exit_code = calling_exit_code;
  printf("Clean Exit Code %d\n", exit_code);
  usleep(1000000);
  char Commnd[255];
  sprintf(Commnd,"stty echo");
  system(Commnd);
  exit(exit_code);
}


static void terminate(int dummy)
{
  app_exit = true;
  printf("\nTerminate\n");
  //clearScreen(0, 0, 0);
  LimeOff();
  usleep(100000);
  char Commnd[255];
  sprintf(Commnd,"stty echo");
  system(Commnd);
  sprintf(Commnd,"reset");
  system(Commnd);
  printf("scans = %d\n", tracecount);
  exit(207);
}


int main()
{
  int NoDeviceEvent=0;
  wscreen = 800;
  hscreen = 480;
  int screenXmax, screenXmin;
  int screenYmax, screenYmin;
  int i;
  int pixel;
  int stridecount;
  char response[63];

  uint64_t nextwebupdate = monotonic_ms() + 1000;

  // Catch sigaction and call terminate
  for (i = 0; i < 16; i++)
  {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = terminate;
    sigaction(i, &sa, NULL);
  }

  // Make sure that text writes do not interfere with each other
  pthread_mutex_init(&text_lock, NULL);

  // Check the display type in the config file
  strcpy(response, "Element14_7");
  GetConfigParam(PATH_SCONFIG, "display", response);
  strcpy(DisplayType, response);

  // Check for presence of touchscreen
  for(NoDeviceEvent = 0; NoDeviceEvent < 7; NoDeviceEvent++)
  {
    if (openTouchScreen(NoDeviceEvent) == 1)
    {
      if(getTouchScreenDetails(&screenXmin, &screenXmax, &screenYmin, &screenYmax) == 1) break;
    }
  }
  if(NoDeviceEvent != 7)  // Touchscreen detected
  {
    printf("Touchscreen detected\n");
    touchscreen_present = true;

    // Set correct entry in config file if required.  No need to reboot
    if ((strcmp(DisplayType, "Element14_7") != 0) && (strcmp(DisplayType, "dfrobot5") != 0))
    {
      strcpy(DisplayType, "Element14_7");
      SetConfigParam(PATH_SCONFIG, "display", "Element14_7");
    }

    // Create Touchscreen thread
    pthread_create (&thtouchscreen, NULL, &WaitTouchscreenEvent, NULL);
  }
  else // No touchscreen detected, check for mouse
  {
    if (CheckMouse() == 0)
    {
      mouse_connected = true;
      mouse_active = true;
      printf("Mouse Connected\n");

      // If display not previously set to hdmi, correct it
      if ((strcmp(DisplayType, "hdmi") != 0) && (strcmp(DisplayType, "hdmi480") != 0)
        && (strcmp(DisplayType, "hdmi720") != 0) && (strcmp(DisplayType, "hdmi1080") != 0))
      {
        strcpy(DisplayType, "hdmi720");
        SetConfigParam(PATH_SCONFIG, "display", "hdmi720");
        // need a linux command here to edit the cmdline.txt file and a reboot
        //system ("/home/pi/rpidatv/scripts/set_display_config.sh");
        //system ("sudo reboot now");
      }

      // And start the mouse listener thread
      printf("Starting Mouse Thread\n");
      pthread_create (&thmouse, NULL, &WaitMouseEvent, NULL);
    }
    else // No touchscreen or mouse, so check webcontrol is enabled
    {
      printf("Mouse not Connected\n");

      SetConfigParam(PATH_SCONFIG, "webcontrol", "enabled");
      webcontrol = true;

      // If display not previously set to hdmi, correct it
      if ((strcmp(DisplayType, "hdmi") != 0) && (strcmp(DisplayType, "hdmi480") != 0)
        && (strcmp(DisplayType, "hdmi720") != 0) && (strcmp(DisplayType, "hdmi1080") != 0))
      {
        strcpy(DisplayType, "hdmi720");
        SetConfigParam(PATH_SCONFIG, "display", "hdmi720");
        // need a linux command here to edit the cmdline.txt file and a reboot
        //system ("/home/pi/rpidatv/scripts/set_display_config.sh");
        //system ("sudo reboot now");
      }
    }
  }
  printf("Completed Screen and Mouse checks\n");

  // Calculate screen parameters
  scaleXvalue = ((float)screenXmax-screenXmin) / wscreen;
  printf ("X Scale Factor = %f\n", scaleXvalue);
  printf ("wscreen = %d\n", wscreen);
  printf ("screenXmax = %d\n", screenXmax);
  printf ("screenXmim = %d\n", screenXmin);
  scaleYvalue = ((float)screenYmax-screenYmin) / hscreen;
  printf ("Y Scale Factor = %f\n", scaleYvalue);
  printf ("hscreen = %d\n", hscreen);

  Define_Menu1();
  Define_Menu2();
  Define_Menu3();
  Define_Menu4();
  Define_Menu5();
  Define_Menu6();
  Define_Menu7();
  Define_Menu8();
  Define_Menu9();
  Define_Menu10();
  Define_Menu11();
  Define_Menu12();
  Define_Menu13();
  
  Define_Menu41();

  CheckConfigFile();
  ReadSavedParams();

  // Start Wiring Pi
  wiringPiSetup();

  ContScan = true;
  ModeChanged = true;

  printf("Creating wait button thread\n");
  // Create Wait Button thread
  pthread_create (&thbutton, NULL, &WaitButtonEvent, NULL);

  if (KeyLimePiEnabled == true)
  {
    printf("Creating Panel Monitor thread\n");
    // Create Panel Monitor Thread
    if(pthread_create(&thPanelMonitor, NULL, PanelMonitor_thread, &app_exit))
    {
      fprintf(stderr, "Error creating %s pthread\n", "Lime");
      return 1;
    }
  }

  printf("Initalising screen\n");
  // Initialise direct access to the 7 inch screen
  initScreen();

  MsgBox4("Starting the Band Viewer", "Profiling FFTs on first use", "Please wait 80 seconds", "No delay next time");

  printf("Profiling FFTs..\n");
  fftwf_import_wisdom_from_filename("/home/pi/.fftwf_wisdom");
  main_fft_init();
  fftwf_export_wisdom_to_filename("/home/pi/.fftwf_wisdom");
  printf("FFTs Done.\n");

  /* Setting up buffers */
  buffer_circular_init(&buffer_circular_iq_main, sizeof(buffer_iqsample_t), 4096*1024);

  usleep(100000);

  MsgBox4("Starting the KeyLimePi VNA", " ", "Please wait", " ");
  
  normalised = false;
  initSource();

  if (strcmp(Source, "lime") == 0)
  {
    // Check that there is a Lime here
    LimeOPOnRequested = true;
    while(LimeOPOn == false)
    {
      printf("Waiting for Lime calibration to finish...\n");
      usleep(1000000);
    }
    LimeStarted = true;
  }

  if (strcmp(Source, "pluto") == 0)
  {
    // Check that there is a Pluto here
    PlutoOPOnRequested = true;
    while(PlutoOPOn == false)
    {
      printf("Waiting for Pluto calibration to finish...\n");
      usleep(1000000);
    }
  }

  // Create Receive measuring thread
  if(pthread_create(&thMeasure, NULL, Measure_thread, &app_exit))  // Measure
  {
      printf("Error creating measure pthread\n");
  }

  while(app_exit == false)                // Loop for each sweep
  {
    new_sweep = true;

    if (ModeChanged == true)  // Set up screen
    {
      DrawEmptyScreen();  // Clear, then grid or smith
      DrawYaxisLabels();  // dB or degrees calibration on LHS
      DrawSettings();     // Start, Stop, Ref level and Title
      UpdateWindow();     // Menu Buttons
      ModeChanged = false;
    }

    activescan = true;

    if (normalise_requested == true)
    {
      normalising = true;
      normalised = false;
      normalise_requested = false;
      printf("Start Normalising\n");
    }

    // Fetch first sample ----------------------------------

    setOutput((int64_t)centrefreq * 1000 + (0 - 250) * (int64_t)freqspan * 1000 / 500);
    while (read_stream == true)  // Wait for VCO to settle and the measurement
    {
      usleep(100);
    }

    if ((strcmp(Mode, "gain") == 0) || (strcmp (Mode, "phase") == 0))
    {
      scaledadresult[0] = scaled_data;

      if (normalised == false)
      {
        y[0] = scaledadresult[0];
      }
      else
      {
        y[0] = scaledadresult[0] + norm[0];
      }

      if (normalising == true)
      {
        norm[0] = normleveloffset - scaledadresult[0];
      }
       y[0] = limit_y(y[0]);
    }

    if (strcmp(Mode, "smith") == 0)
    {
      // Calculate first point
      if (normalised == false)
      {
        smith_x[0] = 350 + (int)(700.0 * display_i);
        smith_y[0] = 270 + (int)(700.0 * display_q);
      }
      else
      {
        smith_x[0] = 350 + (int)(norm_factor[0] * display_i);
        smith_y[0] = 270 + (int)(norm_factor[0] * display_q);
      }

      if (normalising == true)
      {
        norm_factor[0] = 200.0 / sqrt(display_i * display_i + display_q * display_q);
      }

      // Erase first 2 lines of previous scan
      if (first_smith == false)
      {
        DrawAALine(previous_smith_x[0], previous_smith_y[0], previous_smith_x[stride], previous_smith_y[stride], 0, 0, 0, 0, 0, 0);
        DrawAALine(previous_smith_x[stride], previous_smith_y[stride], previous_smith_x[2 * stride], previous_smith_y[2 * stride], 0, 0, 0, 0, 0, 0);
      }

      publish();
    }
      
    // Fetch second sample ------------------------------------------------

    setOutput((int64_t)centrefreq * 1000 + (stride - 250) * (int64_t)freqspan * 1000 / 500);
    while (read_stream == true)  // Wait for VCO to settle and the measurement
    {
      usleep(100);
    }

    if ((strcmp(Mode, "gain") == 0) || (strcmp (Mode, "phase") == 0))
    {
      scaledadresult[stride] = scaled_data;

      // Put this sample in the y[stride] bucket and normalise it

      if (normalised == false)
      {
        y[stride] = scaledadresult[stride];
      }
      else
      {
        y[stride] = scaledadresult[stride] + norm[stride];
      }

      if (normalising == true)
      {
        norm[stride] = normleveloffset - scaledadresult[stride];
      }

      y[stride] = limit_y(y[stride]);

      // Now calculate y[1], normalise and store

      scaledadresult[1] = scaledadresult[0] + (scaledadresult[stride] - scaledadresult[0]) / stride;

      if (normalised == false)
      {
        y[1] = scaledadresult[1];
      }
      else
      {
        y[1] = scaledadresult[1] + norm[1];
      }

      if (normalising == true)
      {
        norm_factor[pixel] = 200.0 / sqrt(display_i * display_i + display_q * display_q);
        norm_angle[pixel] = -1.0 * atan2(display_q, display_i);
      }
  
      y[1] = limit_y(y[1]);
      stridecount = 1;
    }

    if ((strcmp(Mode, "smith") == 0) && (stride == 1))  //  Not used if stride > 1
    {
      // Erase 3rd line of previous scan
      if (first_smith == false)
      {
        DrawAALine(previous_smith_x[2], previous_smith_y[2], previous_smith_x[3], previous_smith_y[3], 0, 0, 0, 0, 0, 0);
      }

      // Calculate second point
      if (normalised == false)
      {
        smith_x[1] = 350 + (int)(700.0 * display_i);
        smith_y[1] = 270 + (int)(700.0 * display_q);
      }
      else
      {
        smith_x[1] = 350 + (int)(norm_factor[1] * display_i);
        smith_y[1] = 270 + (int)(norm_factor[1] * display_q);
      }

      // Draw first line
      DrawAALine(smith_x[0], smith_y[0], smith_x[1], smith_y[1], 0, 0, 0, 255, 255, 0);

      if (normalising == true)
      {
        norm_factor[pixel] = 200.0 / sqrt(display_i * display_i + display_q * display_q);
        norm_angle[pixel] = -1.0 * atan2(display_q, display_i);
      }

      publish();
    }

    if (strcmp(Mode, "smith") == 0)
    {
      stridecount = 1;
    }

    for (pixel = 2; pixel < 500; pixel++)  // Subsequent Samples -----------------------
    {
      if ((strcmp(Mode, "gain") == 0) || (strcmp (Mode, "phase") == 0))
      {
        if (stride == 1)
        {
          setOutput((int64_t)centrefreq * 1000 + (pixel - 250) * (int64_t)freqspan * 1000 / 500);
          while (read_stream == true)  // Wait for VCO to settle and the measurement
          {
            usleep(100);
          }

          scaledadresult[pixel] = scaled_data;
        }

        if (stride != 1)
        {
          if (pixel < (stridecount * stride))
          {
            scaledadresult[pixel] = scaledadresult[(stridecount - 1) * stride]
                                  + (scaledadresult[stridecount * stride] - scaledadresult[(stridecount - 1) * stride])
                                  *  (pixel - ((stridecount - 1) * stride)) / stride;
          }
          if (pixel == ((stridecount * stride)) && (((stridecount + 1) * stride) <= 500 ))
          {
            setOutput((int64_t)centrefreq * 1000 + ((stridecount + 1) * stride - 250) * (int64_t)freqspan * 1000 / 500);
            while (read_stream == true)  // Wait for VCO to settle and the measurement
            {
              usleep(100);
            }
            scaledadresult[(stridecount + 1) * stride] = scaled_data;
            stridecount++;
          }
        }
        if (normalised == false)
        {
          y[pixel] = scaledadresult[pixel];
        }
        else
        {
          y[pixel] = scaledadresult[pixel] + norm[pixel];
        }

        if (normalising == true)
        {
          norm[pixel] = normleveloffset - scaledadresult[pixel];
        }

        y[pixel] = limit_y(y[pixel]);

        DrawTrace(pixel, y[pixel - 2], y[pixel - 1], y[pixel]);
      }
      publish();  // Each pixel line


      if ((strcmp(Mode, "smith") == 0) && (stride == 1))
      {
        setOutput((int64_t)centrefreq * 1000 + (pixel - 250) * (int64_t)freqspan * 1000 / 500);

        // Erase next line of previous scan
        if ((pixel < 498) && (first_smith == false))
        {
          DrawAALine(previous_smith_x[pixel + 1], previous_smith_y[pixel + 1], previous_smith_x[pixel + 2], previous_smith_y[pixel + 2], 0, 0, 0, 0, 0, 0);
        }

        while (read_stream == true)  // Wait for VCO to settle and the measurement
        {
          usleep(100);
        }

        // Calculate next point  Not used if stride > 1
        if (normalised == false)
        {
          smith_x[pixel] = 350 + (int)(700.0 * display_i);
          smith_y[pixel] = 270 + (int)(700.0 * display_q);
        }
        else
        {
          smith_x[pixel] = 350 + (int)(norm_factor[pixel] * display_i);
          smith_y[pixel] = 270 + (int)(norm_factor[pixel] * display_q);
        }

        // Draw next line
        DrawAALine(smith_x[pixel - 1], smith_y[pixel - 1], smith_x[pixel], smith_y[pixel], 0, 0, 0, 255, 255, 0);

        if (normalising == true)
        {
          norm_factor[pixel] = 200.0 / sqrt(display_i * display_i + display_q * display_q);
          norm_angle[pixel] = -1.0 * atan2(display_q, display_i);
        }

        publish();
      }

      if ((strcmp(Mode, "smith") == 0) && (stride > 1))
      {
        if (pixel == ((stridecount * stride)) && (((stridecount + 1) * stride) <= 500 ))
        {
          setOutput((int64_t)centrefreq * 1000 + ((stridecount + 1) * stride - 250) * (int64_t)freqspan * 1000 / 500);

          // Erase next line of previous scan
          if ((pixel < 500 - (2 * stride)) && (first_smith == false))
          {
            DrawAALine(previous_smith_x[pixel + stride], previous_smith_y[pixel + stride], previous_smith_x[pixel + (2 * stride)], previous_smith_y[pixel + (2 * stride)], 0, 0, 0, 0, 0, 0);
          }

          while (read_stream == true)  // Wait for VCO to settle and the measurement
          {
            usleep(100);
          }

          // Calculate next point

          if (normalised == false)
          {
            smith_x[pixel] = 350 + (int)(700.0 * display_i);
            smith_y[pixel] = 270 + (int)(700.0 * display_q);
          }
          else
          {
            //smith_x[pixel] = 350 + (int)(norm_factor[pixel] * display_i);
            //smith_y[pixel] = 270 + (int)(norm_factor[pixel] * display_q);
            smith_x[pixel] = 350 + (int)(norm_factor[pixel] * (display_i * cos(norm_angle[pixel]) - (display_q * sin(norm_angle[pixel]))));
            smith_y[pixel] = 270 + (int)(norm_factor[pixel] * (display_i * sin(norm_angle[pixel]) + (display_q * cos(norm_angle[pixel]))));
          }

          // Draw next line
          DrawAALine(smith_x[pixel - stride], smith_y[pixel - stride], smith_x[pixel], smith_y[pixel], 0, 0, 0, 255, 255, 0);

          if (normalising == true)
          {
            norm_factor[pixel] = 200.0 / sqrt(display_i * display_i + display_q * display_q);
            norm_angle[pixel] = -1.0 * atan2(display_q, display_i);
          }

          stridecount++;
        }
        publish();
      }

      while (freeze)
      {
        frozen = true;
      }

      // Break out of loop on exit from freeze
      if (frozen == true)
      {
        frozen = false;
        break;
      }
      frozen = false;

      // Break out of per-pixel loop if normalise requested
      if (normalise_requested == true)  // normalise requested
      {
        break;
      }

      // Store previous smith points to allow them to be cleared up
      if (strcmp(Mode, "smith") == 0)
      {
        for (int p = 0; p < 500; p++)
        {
          previous_smith_x[p] = smith_x[p];
          previous_smith_y[p] = smith_y[p];    
	}
      }
      read_stream = false;

    if (markeron == true)
    {
      CalculateMarkers();
      if (strcmp(Mode, "smith") == 0)
      {
        DrawMarkerX(0, 255, 0);
      }
    }


    }                                              // End of per-pixel loop

    activescan = false;

    // Tidy up at the end of a normalising scan
    if (normalising == true)
    {
      normalising = false;
      normalised = true;
      printf("Finished Normalising\n");
    }

    if (markeron == true)
    {
      CalculateMarkers();
    }
    tracecount++;

    publish();

    // Clear flag for first smith
    first_smith = false;

    // Update the web view once persecond
    if (monotonic_ms() >= nextwebupdate)
    {
      UpdateWeb();
      nextwebupdate = nextwebupdate + 1000;         // Set next update for 1 second after the previous
      if (nextwebupdate < monotonic_ms())           // Check for backlog due to a freeze
      {
        nextwebupdate = monotonic_ms() + 1000;      // Set next update for 1 second ahead
      }
    }                                               // End of per-scan loop
  }
  printf("Waiting for Button Thread to exit..\n");
  pthread_join(thbutton, NULL);
  pthread_mutex_destroy(&text_lock);
}

