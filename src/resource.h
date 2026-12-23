#pragma once

// Custom window messages
#define WM_APP_WEATHER_UPDATED  (WM_APP + 101)
#define WM_APP_TRAY             (WM_APP + 102)
#define WM_APP_OPEN_SETTINGS    (WM_APP + 103)
#define WM_APP_SHOW_MENU        (WM_APP + 104)
#define WM_APP_SEARCH_DONE      (WM_APP + 105)
#define WM_APP_AUTO_LOC_DONE    (WM_APP + 106)
#define WM_APP_REQUEST_REFRESH  (WM_APP + 107)

// Tray / Context Menu command IDs
#define IDM_REFRESH             1001
#define IDM_OPEN_WEB            1002
#define IDM_SETTINGS            1003
#define IDM_TOGGLE_VISIBLE      1004
#define IDM_AUTO_START          1005
#define IDM_EXIT                1006

// Settings Dialog Control IDs
#define IDC_MON_MODE            2001
#define IDC_MON_LIST            2002
#define IDC_BTN_MON_SECONDARY   2003
#define IDC_BTN_MON_PRIMARY     2004
#define IDC_BTN_MON_ALL         2005
#define IDC_OFFSET_X            2006
#define IDC_VISUAL_STYLE        2007

#define IDC_LOC_MODE            2010
#define IDC_CITY_NAME           2011
#define IDC_BTN_SEARCH_CITY     2012
#define IDC_LATITUDE            2013
#define IDC_LONGITUDE           2014
#define IDC_SEARCH_STATUS       2015

#define IDC_PROVIDER            2020
#define IDC_QW_HOST             2021
#define IDC_QW_KEY              2022

#define IDC_REFRESH_MIN         2030
#define IDC_TEMP_UNIT           2031
#define IDC_WEB_TARGET          2032
#define IDC_CUSTOM_URL          2033

#define IDC_CHK_TRAY            2040
#define IDC_CHK_AUTOSTART       2041

#define IDC_BTN_APPLY           2050
#define IDC_BTN_OK              2051
#define IDC_BTN_CANCEL          2052
