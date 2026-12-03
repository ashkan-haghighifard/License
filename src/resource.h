#ifndef RESOURCE_H
#define RESOURCE_H

#define IDC_BTN_GET        1001
#define IDC_BTN_GENERATE   1002
#define IDC_BTN_ACTIVATE   1003
#define IDC_BTN_TRANSFER   1004
#define IDC_LIST_SERVERS   1010
#define IDC_EDIT_GASUNITS  1011
#define IDC_EDIT_STEAMUNITS 1012
#define IDC_BTN_BUILDPLANT 1013
#define IDC_BTN_IMPORTHOST 1014
#define IDC_STATUS_BAR     1020
#define IDC_EDIT_STARTIP   1021
#define IDC_EDIT_ENDIP     1022

#define IDC_TAB_MAIN         1030
#define IDC_BTN_PAUSE        1031
#define IDC_BTN_STOP         1032
#define IDC_BTN_RESUME       1033
#define IDC_BTN_BUILDLICENSE 1034  /* قبلا Transfer */
#define IDC_BTN_VERIFYHOSTS  1035  /* فقط host های import شده را ping کند */
#define IDC_CHK_NET_PLANT    1036
#define IDC_CHK_NET_TERMINAL 1037
#define IDC_STATIC_LOGO      1038
#define IDC_EDIT_PLANT_START 1040
#define IDC_EDIT_PLANT_END   1041
#define IDC_EDIT_TERM_START  1042
#define IDC_EDIT_TERM_END    1043
#define IDC_CHK_MANUAL_COUNT 1044
#define IDC_EDIT_ES_COUNT    1045
#define IDC_EDIT_S7_COUNT    1046
#define IDC_EDIT_SU_COUNT    1047
#define IDC_EDIT_PU_COUNT    1048
#define IDC_EDIT_OT_COUNT    1049
#define IDC_BTN_LOADLOGO     1050
#define IDC_EDIT_FIND        1051
#define IDC_BTN_FIND         1052
#define IDC_BTN_CLEAR        1053

#define IDM_FILE_SAVE   2001
#define IDM_FILE_EXIT   2002
#define IDM_HELP_TOPICS 2003
#define IDM_HELP_ABOUT  2004

/* شبکه‌های ثابت نیروگاه (طبق گفته‌ی کاربر) */
#define NET_TERMINAL_BASE  "142.124.0.0"   /* /16 */
#define NET_PLANT_BASE     "192.168.1.0"   /* /24 */

/* ListView columns */
#define COL_HOSTNAME   0
#define COL_IP1        1
#define COL_MAC1       2
#define COL_IP2        3
#define COL_MAC2       4
#define COL_TYPE       5
#define COL_UNIT       6
#define COL_STATUS     7
#define COL_SIGNATURE  8

#endif
