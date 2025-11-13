/*----------------------------------------------------------------------------/
/  TT - Tiny Terminal  R0.3c (C)ChaN, 2005-2020
/-----------------------------------------------------------------------------/
/ TT is a simple terminal program for embedded projects. It is a free software
/ opened under license policy of GNU GPL.

   Copyright (C) 2020, ChaN, all right reserved.

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are met:

   * Redistributions of source code must retain the above copyright
     notice, this list of conditions and the following disclaimer.

   * Redistributions in binary form must reproduce the above copyright
     notice, this list of conditions and the following disclaimer in
     the documentation and/or other materials provided with the
     distribution.

   * Neither the name of the copyright holders nor the names of
     contributors may be used to endorse or promote products derived
     from this software without specific prior written permission.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
  AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
  IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
  ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
  LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
  CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
  SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
  INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
  CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
  ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
  POSSIBILITY OF SUCH DAMAGE. 
*/


#include <windows.h>
#include <commdlg.h>
#include <winuser.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>


#define	INIFILE		"tt.ini"

#define TMR_HANG	200	/* Hang-up (DTR=OFF) time */
#define TMR_BREAK	200	/* Break (TXD='0') time */
#define	CTRL_ATTR	(FOREGROUND_RED | FOREGROUND_GREEN)

/* Keyboard/Internal command */
#define	KCMD_EXIT	1	/* Alt-X */
#define	KCMD_SWLOG	2	/* Alt-L */
#define KCMD_HANG	3	/* Alt-H */
#define KCMD_BREAK	4	/* Alt-B */
#define	KCMD_VIEW	5	/* Alt-V */
#define	KCMD_BINARY	6	/* Alt-T */
#define	KCMD_XMODEM	7	/* Alt-Y */
#define	KCMD_STOP	8	/* Esc */
#define KCMD_BPSUP	9	/* Alt-Up */
#define KCMD_BPSDN	10	/* Alt-Down */
#define KCMD_PORTUP	11	/* Alt-Right */
#define KCMD_PORTDN	12	/* Alt-Left */
#define KCMD_SWITCH	20	/* Alt-P */
#define RCVR_EXIT	21	/* Terminate receiving thread */
#define RCVR_HALT	22	/* Halt receiving thread */
#define RCVR_HALTING	23	/* Receiving thread is halting */

/* XMODEM control chars */
#define	SOH		0x01
#define	EOT		0x04
#define	ACK		0x06
#define	NAK		0x15
#define	CAN		0x18


/* Handles */
volatile HANDLE hComm = INVALID_HANDLE_VALUE;	/* Handle of open comm port */
volatile HANDLE hLog = INVALID_HANDLE_VALUE;	/* Handle of open log file */
HANDLE hTransmit = INVALID_HANDLE_VALUE;		/* Handle of transmission file */

HANDLE hKey, hScreen, hRcvrThread;				/* Handles of console and background thread */
CONSOLE_SCREEN_BUFFER_INFO ScreenInfo;			/* Original screen attrribute */

/* Control flags and buffers */
volatile int RcvrCmd;		/* Command to the receiving thread */
volatile int nTxb;			/* Number of data bytes in Txb[] */
volatile char Rxc, Xmode, Xseq;	/* XMODEM: Received byte, Mode (Init(0), SUM(1) or CRC(2)), Sequence number */
char Txb[256];				/* Transmission buffer */
BYTE Rxb[1024];				/* Receive buffer */
volatile BOOL fDump;		/* Display mode (0:TTY, 1:HEX) */
volatile DWORD DumpOfs;		/* Dump address in HEX mode */

/* Auto transmission controls */
int AutoXmit, FileSize, FilePtr;	/* Xmit mode, file size, file pointer */

/* File/Title strings */
char sTitle[256], sLogFileTitle[_MAX_PATH];
char sLogFile[_MAX_PATH], sOpenFile[_MAX_PATH];

/* Port controls and configurations */
DCB comDcb;
int comPort = 1;
int comBps = 9600;
int comData = 8;
int comStop = ONESTOPBIT;
int comParity = NOPARITY;
BOOL comCtsflow = FALSE;
int comPol = 0;				/* Signal polarity - b0:Invert DTR, b1:Invert DSR, b2:Invert TXD (no transmission) */
int comHelp = 1;


const char Usage1[] =
	"TT - Tiny Terminal R0.3c (C)ChaN, 2020\n\n"
	"Command line parameters:\n"
	" port=1,n81,9600 : Initial port number, format, bit rate\n"
	" bps=9600        : Bit rate\n"
	" flow=on         : RTS/CTS flow control (on,off)\n"
    " pol=0           : Invert outputs (b0:DTR, b1:RTS, b2:TXD w/o tx)\n"
	" log=<file>      : Initial log file\n"
	" help=1          : Display keyboard command at start-up\n"
	" *These options can also be put in the \"tt.ini\".\n\n"
	;

const char Usage2[] =
	"Keyboard command:\n"
	" Alt-X : Exit program\n"
	" Alt-L : Start/Stop logging to a file\n"
	" Alt-V : Switch view mode, TTY and HEX\n"
	" Alt-T : Transmit a file as byte stream\n"
	" Alt-Y : Transmit a file in XMODEM\n"
	" Alt-H : Hang-up (Invert DTR for 300ms)\n"
	" Alt-B : Break (Set TXD '0' for 300ms)\n"
	" Alt-P : Switch port open\n"
	" Alt-<nums> : Transmit a byte by number (e.g. 0 sends a '\\0', 122 sends a 'z')\n"
	" Alt-Up/Down : Change bit rate\n"
	" Alt-Left/Right : Change port number\n"
	;




void set_title (void)
{
	char frm[4];


	if (hComm != INVALID_HANDLE_VALUE) {
		frm[0] = (comParity == ODDPARITY) ? 'O' : ((comParity == EVENPARITY) ? 'E' : 'N');	/* Parity */
		frm[1] = comData + '0';																/* Data bits */
		frm[2] = (comStop == TWOSTOPBITS) ? '2' : '1';										/* Stop bits */
		frm[3] = 0;
		sprintf(sTitle, "TinyTerminal [COM%u:%s:%ubps]", comPort, frm, comBps);
	} else {
		sprintf(sTitle, "TinyTerminal [COM%u:<Disabled>]", comPort);
	}

	if (hLog != INVALID_HANDLE_VALUE) {
		sprintf(sTitle + strlen(sTitle), " - %s", sLogFileTitle);	/* Log file name */
	}
	if (AutoXmit) {
		sprintf(sTitle + strlen(sTitle), " [Send: %u%%]", 100 * FilePtr / FileSize); 	/* Transmission status */
	}

	SetConsoleTitle(sTitle);
}




UINT CALLBACK ofnhook (HWND hdlg, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == WM_INITDIALOG) {		/* Bring dialog window front when it opened */
		SetForegroundWindow(GetParent(hdlg));
	}

	return 0;
}




void switch_logging (void)
{
	OPENFILENAME lfn;


	if (hLog != INVALID_HANDLE_VALUE) {
		CloseHandle(hLog);
		hLog = INVALID_HANDLE_VALUE;
	}
	else {
		lfn.lStructSize			= sizeof (OPENFILENAME);
		lfn.Flags				= OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER | OFN_ENABLEHOOK;
		lfn.hwndOwner			= FindWindow(0, sTitle);
		lfn.lpstrTitle			= "Open Logfile to Append";
		lfn.lpstrInitialDir		= 0;
		lfn.lpstrFilter			= "Log Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0\0";
		lfn.lpstrCustomFilter	= 0;
		lfn.nFilterIndex		= 0;
		lfn.lpstrDefExt			= "txt";
		lfn.lpstrFile			= sLogFile;
		lfn.nMaxFile			= sizeof sLogFile;
		lfn.lpstrFileTitle		= sLogFileTitle;
		lfn.nMaxFileTitle		= sizeof sLogFileTitle;
		lfn.lpfnHook			= ofnhook;
		if (GetSaveFileName(&lfn)) {
			hLog = CreateFile(sLogFile, GENERIC_WRITE, 0, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
			if (hLog != INVALID_HANDLE_VALUE) {
				SetFilePointer(hLog, 0, 0, FILE_END);
			}
		}
	}
	set_title();
}




/* Get chekcsum of the data block */
int create_sum(BYTE *buf, int cnt, int mode)
{
	int n, i;
	DWORD sum = 0;


	if (mode == 1) {	/* SUM */
		for (i = 0; i < cnt; sum += buf[i++]) ;
		buf[i] = (BYTE)sum;
		cnt += 1;
	}
	if (mode == 2) {	/* CRC-CCITT */
		for (i = 0; i < cnt; i++) {
			sum |= buf[i];
			for (n = 0; n < 8; n++) {
				sum <<= 1;
				if (sum & 0x1000000) sum ^= 0x1102100;
			}
		}
		buf[i++] = (BYTE)(sum >> 16);
		buf[i++] = (BYTE)(sum >> 8);
		cnt += 2;
	}

	return cnt;
}



/* Start transmission process */
void start_transmisson (int cmd)
{
	OPENFILENAME lfn;
	BY_HANDLE_FILE_INFORMATION finfo;


	if (hComm == INVALID_HANDLE_VALUE || AutoXmit || (comData != 8 && cmd == KCMD_XMODEM)) {
		MessageBeep(MB_OK);
		return;
	}

	lfn.lStructSize			= sizeof (OPENFILENAME);
	lfn.Flags				= OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER | OFN_ENABLEHOOK;
	lfn.hwndOwner			= FindWindow(0, sTitle);
	lfn.lpstrTitle			= (cmd == KCMD_XMODEM) ? "Transmit a file in XMODEM" : "Transmit a file as byte stream";
	lfn.lpstrInitialDir		= 0;
	lfn.lpstrFilter			= "All Files (*.*)\0*.*\0\0";
	lfn.lpstrCustomFilter	= 0;
	lfn.nFilterIndex		= 0;
	lfn.lpstrDefExt			= 0;
	lfn.lpstrFile			= sOpenFile;
	lfn.nMaxFile			= sizeof sOpenFile;
	lfn.lpstrFileTitle		= 0;
	lfn.nMaxFileTitle		= 0;
	lfn.lpfnHook			= ofnhook;
	if (GetOpenFileName(&lfn)) {
		hTransmit = CreateFile(sOpenFile, GENERIC_READ, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
		if (hTransmit != INVALID_HANDLE_VALUE) {
			GetFileInformationByHandle(hTransmit, &finfo);
			FilePtr = 0; FileSize = finfo.nFileSizeLow;
			Xmode = 0; AutoXmit = cmd;
			set_title();
		}
	}
}



/* Stop on-going transmission process */
void stop_transmisson (void)
{
	if (hTransmit != INVALID_HANDLE_VALUE) {
		CloseHandle(hTransmit);
		hTransmit = INVALID_HANDLE_VALUE;
		AutoXmit = 0;
		set_title();
		MessageBeep(MB_OK);
	}
}



/* Get receiving thread away from the comm port */
void rcvr_halt (int stop)
{
	if (stop) {	/* Stop thread */
		RcvrCmd = RCVR_HALT;
		while (RcvrCmd != RCVR_HALTING) Sleep(1);
	} else {	/* Start thread */
		RcvrCmd = 0;
	}
}



/* Initialize port settings */
int init_port (HANDLE h)
{
	COMMTIMEOUTS tmo = {0, 0, 10, 1, 10};	/* Rx:10ms, Tx:n+10ms */
	DCB dcb;


	dcb.DCBlength = sizeof dcb;
	if (!GetCommState(h, &dcb)) return 0;	/* Get current port settings and modity it */

	dcb.BaudRate = comBps;		/* Set speed */
	dcb.ByteSize = comData;		/* Set data bits (7 or 8) */
	dcb.StopBits = comStop;		/* Set stop bits (1 or 2) */
	dcb.Parity = comParity;		/* Set parity bit (none, odd or even) */
	dcb.fParity = FALSE;		/* Disable parity error check */
	dcb.fOutxCtsFlow = (comPol & 2) ? FALSE : comCtsflow;	/* Set RTS/CTS flow control (force disabled when inverted RTS) */
	dcb.fOutxDsrFlow = FALSE;	/* Disable DTR/DSR flow control */
	dcb.fOutX = FALSE; dcb.fInX = FALSE;	/* Disable software flow controls */
	dcb.fRtsControl = (comPol & 2) ? RTS_CONTROL_DISABLE : (comCtsflow ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE);	/* Set RTS state */
	dcb.fDtrControl = (comPol & 1) ? DTR_CONTROL_DISABLE : DTR_CONTROL_ENABLE;	/* Set DTR state */
	dcb.fDsrSensitivity = FALSE;	/* Ignore DSR status for receiving */
	dcb.fNull = FALSE;			/* Receive null byte */
	dcb.fAbortOnError = FALSE;	/* Ignore any error */
	while (!SetCommState(h, &dcb)) {
		if (dcb.BaudRate > 115200) {	/* High bit rate rejected? */
			dcb.BaudRate = 115200; continue;
		}
		if (dcb.BaudRate < 300) {		/* Low bit rate rejected? */
			dcb.BaudRate = 300; continue;
		}
		return 0;
	}
	if (!SetCommTimeouts(h, &tmo)) return 0;	/* Set timeouts */

	if (comPol & 4) EscapeCommFunction(h, SETBREAK);	/* Set TXD inverted if needed */

	/* Flush garbage characters */
	EscapeCommFunction(h, (comPol & 1) ? SETDTR : CLRDTR);
	Sleep(100);
	PurgeComm(h, PURGE_RXABORT|PURGE_RXCLEAR);
	EscapeCommFunction(h, (comPol & 1) ? CLRDTR : SETDTR);

	comBps = dcb.BaudRate;				/* Current bps */
	memcpy(&comDcb, &dcb, sizeof dcb);	/* Current port settings */
	nTxb = 0;	/* Clear read buffer */

	return 1;
}



/* Open/Change comm port */
void open_port (int cmd)
{
	int pn, dir;
	HANDLE h;
	char str[20];


	switch (cmd) {
	case KCMD_PORTUP:	/* Next upper port number */
		dir = 1;
		break;
	case KCMD_PORTDN:	/* Next lower port number */
		dir = -1;
		break;
	case KCMD_SWITCH:	/* Toggle port opened/closed */
		if (hComm != INVALID_HANDLE_VALUE) {	/* Close open port? */
			rcvr_halt(1);		/* Suspend receiving thread */
			CloseHandle(hComm);	/* Close the port */
			hComm = INVALID_HANDLE_VALUE;
			rcvr_halt(0);		/* Resume receiving thread */
			set_title();
			return;
		}
		/* Fall default (open close port) */
	default:			/* Open current port */
		sprintf(str, "\\\\.\\COM%u", comPort);	/* Port name */
		h = CreateFile(str, GENERIC_READ|GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
		if (h != INVALID_HANDLE_VALUE) {	/* Opened? */
			if (init_port(h)) {	/* */
				hComm = h;
			} else {			/* */
				CloseHandle(h);
				MessageBeep(MB_OK);
			}
		} else {	/* Failed to open */
			MessageBeep(MB_OK);
		}
		set_title();
		return;
	}

	/* Change port number next */
	pn = comPort;		/* Current setting */
	for (;;) {	/* Find next available port */
		pn += dir;
		if (pn < 1 || pn > 99) {	/* No port available next? */
			MessageBeep(MB_OK);
			return;
		}
		sprintf(str, "\\\\.\\COM%u", pn);
		h = CreateFile(str, GENERIC_READ|GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
		if (h != INVALID_HANDLE_VALUE) {
			if (init_port(h)) {
				rcvr_halt(1);		/* Suspend receiving thread */
				if (hComm != INVALID_HANDLE_VALUE) CloseHandle(hComm);	/* Close current port */
				hComm = h; 			/* Set new port as current port */
				comPort = pn; set_title();
				rcvr_halt(0);		/* Resume receiving thread */
				return;
			} else {
				CloseHandle(h);
			}
		}
	}
}




void change_bps (int cmd)
{
	const int bpstbl[] = {300, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600};
	int i;


	if (hComm == INVALID_HANDLE_VALUE || AutoXmit) {	/* Reject if not opened or auto-transmission is in progress */
		MessageBeep(MB_OK);
		return;
	}

	for (i = sizeof bpstbl / sizeof bpstbl[0] - 1; i && comBps < bpstbl[i]; i--) ;	/* Snap to nearest lower rate */
	switch (cmd) {
	case KCMD_BPSUP:	/* Set next faster */
		if (i < sizeof bpstbl / sizeof bpstbl[0] - 1) {
			i++;
		} else {
			MessageBeep(MB_OK);	/* Fastest */
		}
		break;
	case KCMD_BPSDN:	/* Set next slower */
		if (i) {
			i--;
		} else {
			MessageBeep(MB_OK);	/* Lowest */
		}
		break;
	default:
		return;
	}

	comDcb.BaudRate = bpstbl[i];
	rcvr_halt(1);
	if (SetCommState(hComm, &comDcb)) {	/* Change succeeded? */
		comBps = comDcb.BaudRate;
		set_title();
	} else {							/* Change rejected */
		comDcb.BaudRate = comBps;
		MessageBeep(MB_OK);
	}
	rcvr_halt(0);
}




int get_column (char **src, char *dst, int sz)
{
	BYTE c;
	int ret = 0;


	while (1) {
		c = **src;
		if (c < ' ') break;
		(*src)++;
		if (c == ',') break;
		if (sz > 1) {
			*dst++ = c;
			sz--;
		} else {
			ret = 1;
		}
	}
	*dst++ = 0;

	return ret;
}



/* Configure program by command line and ini file */
int load_cfg(int argc, char **argv)
{
	char *cp, *sp, *cmdlst[20], cmdbuff[256], str[10];
	char inifile[_MAX_PATH], *dmy;
	int cmd, n;
	FILE *fp;


	/* Initial directory for comdlg */
	GetCurrentDirectory(sizeof sLogFile, sLogFile);
	cp = sLogFile + strlen(sLogFile);
	if (strchr(sLogFile, '\\') != (cp - 1)) {
		strcpy(cp, "\\*.txt");
	}

	/* Import commands from ini file */
	fp = fopen(INIFILE, "rt");			/* Open ini file in current dir */
	if (!fp && SearchPath(0, INIFILE, 0, sizeof inifile, inifile, &dmy)) {
		fp = fopen(inifile, "rt");		/* Open ini file in search path */
	}
	cmd = 0;
	if (fp) {
		cp = cmdbuff;
		while (cmd < 20 - 1 && fgets(cp, cmdbuff + sizeof cmdbuff - cp, fp) && *cp > ' ') {
			sp = strstr(cp, "\n");
			if (sp) *sp = '\0';
			cmdlst[cmd++] = cp; cp += strlen(cp) + 1;
		}
		fclose(fp);
	}

	/* Import commands from argument */
	while (cmd < 20 - 1 && --argc) cmdlst[cmd++] = *++argv;
	cmdlst[cmd] = 0;

	if (!cmdlst[0]) return 0;	/* No parameter? */

	/* Analyze command parameters... */
	for (cmd = 0; cmdlst[cmd]; cmd++) {
		cp = cmdlst[cmd];
		if (strstr(cp, "port=") == cp) {
			cp += 5;
			get_column(&cp, str, sizeof str);
			n = atoi(str);
			if (n) comPort = n;
			get_column(&cp, str, sizeof str);
			if (str[0]) {
				if (tolower(str[0]) == 'n') comParity = NOPARITY;
				if (tolower(str[0]) == 'o') comParity = ODDPARITY;
				if (tolower(str[0]) == 'e') comParity = EVENPARITY;
				if (str[1]) {
					if (str[1] == '8') comData = 8;
					if (str[1] == '7') comData = 7;
					if (str[2]) {
						if (str[2] == '1') comStop = ONESTOPBIT;
						if (str[2] == '2') comStop = TWOSTOPBITS;
					}
				}
			}
			get_column(&cp, str, sizeof str);
			n = atoi(str);
			if (n) comBps = n;
			continue;
		}
		if (strstr(cp, "help=") == cp) {
			comHelp = atoi(cp+5);
			continue;
		}
		if (strstr(cp, "bps=") == cp) {
			n = atoi(cp+4);
			if (n) comBps = n;
			continue;
		}
		if (strstr(cp, "pol=") == cp) {
			n = atoi(cp+4);
			if (n) comPol = n;
			continue;
		}
		if (strstr(cp, "flow=") == cp) {
			if (strstr(cp+5, "on") == cp+5) comCtsflow = TRUE;
			if (strstr(cp+5, "off") == cp+5) comCtsflow = FALSE;
			continue;
		}
		if (strstr(cp, "log=") == cp) {
			hLog = CreateFile(cp+4, GENERIC_WRITE, 0, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
			if (hLog != INVALID_HANDLE_VALUE) {
				SetFilePointer(hLog, 0, 0, FILE_END);
				GetFileTitle(cp+4, sLogFileTitle, sizeof sLogFileTitle);
			}
			continue;
		}
		return 0;
	} /* for */

	return 1;
}



/*---------------------*/
/* Port control thread */
/*---------------------*/

DWORD WINAPI RcvrThread (LPVOID parms)
{
	BYTE tbuff[17], b, c, ctrl;
	BYTE str[24];
	DWORD d, sc, i, nrc;


	for (;;) {
		if (RcvrCmd == RCVR_EXIT) break;		/* Exit thread command? */
		if (RcvrCmd == RCVR_HALT) RcvrCmd = RCVR_HALTING;	/* Enter halt mode? */
		if (RcvrCmd == RCVR_HALTING || hComm == INVALID_HANDLE_VALUE) {	/* Is the comm port not accessible? */
			Sleep(10); continue;	/* Get away from comm function */
		}

		if (RcvrCmd == KCMD_HANG) {		/* Hang-up request? */
			RcvrCmd = 0;
			EscapeCommFunction(hComm, (comPol & 1) ? SETDTR : CLRDTR);	/* Invert DTR */
			Sleep(TMR_HANG);
			EscapeCommFunction(hComm, (comPol & 1) ? CLRDTR : SETDTR);	/* Invert DTR */
		}

		if (RcvrCmd == KCMD_BREAK) {	/* Break request? */
			RcvrCmd = 0;
			if (!(comPol & 4)) {	/* Valid when TXD normal polarity */
				EscapeCommFunction(hComm, SETBREAK);	/* Set TXD space */
				Sleep(TMR_BREAK);
				EscapeCommFunction(hComm, CLRBREAK);	/* Set TXD mark */
			}
		}

		if (nTxb) {	/* Transmission data available? */
			i = nTxb;
			if (!(comPol & 4)) WriteFile(hComm, Txb, nTxb, &i, 0);	/* Write transmission data (only when TXD normal polarity) */
			nTxb -= i;
			if (nTxb) memmove(Txb, Txb + i, nTxb);	/* Snip send data bytes */
		}

		ReadFile(hComm, Rxb, sizeof Rxb, &nrc, 0);	/* Read received data */
		if (nrc == 0) continue;		/* No data? */
		if (AutoXmit == KCMD_XMODEM) {	/* Do not display if XMODEM is in progress */
			Rxc = Rxb[nrc - 1];	/* Get XMODEM control character */
			continue;
		}

		if (fDump) {	/* HEX dump mode */
			for (i = 0; i < nrc; i++) {
				b = DumpOfs & 15; c = Rxb[i];	/* Offset and character */
				tbuff[b] = (c >= 0x20 && c <= 0x7E) ? c : '.';	/* Set text block */
				switch(b) {
					case 0:		/* Start of line */
						sprintf(str, "%08X: %02X", DumpOfs, c);
						sc = 12;
						break;
					case 15:	/* End of line */
						tbuff[16] = 0;
						sprintf(str, " %02X  %s\r\n", c, tbuff);
						sc = 23;
						break;
					default:	/* Intermediate line */
						sprintf(str, "%c%02X", b == 8 ? '-' : ' ', c);
						sc = 3;
				}
				WriteConsole(hScreen, str, sc, &d, 0);
				if (hLog != INVALID_HANDLE_VALUE) WriteFile(hLog, str, sc, &d, 0);	/* Write log file */
				DumpOfs++;
			}
		} else {	/* TTY mode */
			if (hLog != INVALID_HANDLE_VALUE) WriteFile(hLog, Rxb, nrc, &d, 0);	/* Write log file */
			i = b = 0;
			do {
				sc = 0; c = Rxb[i]; 
				if (c < ' ' && c != '\r' && c != '\n' && c != '\b' && c != '\t') {	/* Control char? */
					ctrl = 1;
					do {	/* Get a block of control chars */
						Rxb[i + sc] += '@';	/* Ctrl-A ==> Colored 'A' */
						sc++; nrc--;
						c = Rxb[i + sc];
						if (c == '\a') b = 1;	/* Beep? */
					} while (nrc && c < ' ' && c != '\r' && c != '\n' && c != '\b' && c != '\t');
				} else {	/* Normal char */
					ctrl = 0;
					do {	/* Get a block of normal chars */
						sc++; nrc--;
						c = Rxb[i + sc];
					} while (nrc && (c >= 0x20 || c == '\r' || c == '\n' || c == '\b' || c == '\t'));
				}
				if (ctrl) SetConsoleTextAttribute(hScreen, (WORD)((ScreenInfo.wAttributes & (BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE | BACKGROUND_INTENSITY)) | CTRL_ATTR));	/* Control characters are in colored */
				WriteConsole(hScreen, &Rxb[i], sc, &d, 0);
				if (ctrl) SetConsoleTextAttribute(hScreen, ScreenInfo.wAttributes);	/* Normal */
				i += sc;
			} while (nrc);
			if (b) MessageBeep(MB_OK);
		}
	}

	RcvrCmd = 0;
	return 0;
}



/*------------------------------------------*/
/* Key input/transmission control procedure */
/*------------------------------------------*/

int proc_key (void)
{
	char astr[3];
	int c, kcmd, nchr, nc;
	WCHAR wc;
	DWORD n;
	INPUT_RECORD ir;
	static BYTE xbuf[136];
	static int xsize, val, dc;


	if (AutoXmit && !nTxb) {	/* Auto transmission mode? */
		if (AutoXmit == KCMD_BINARY) {	/* Binary stream transmission */
			ReadFile(hTransmit, Txb, sizeof Txb, &nc, 0);
			FilePtr += nc;
			if (nc) {
				nTxb = nc;
			} else {
				stop_transmisson();
			}
			set_title();
		} else {						/* XMODEM transmission */
			if ((c = Rxc) != 0) {	/* Get response from receiver */
				Rxc = 0;
				if (Xmode == 0) {	/* Starting XMODEM (determine sum or crc) */
					xbuf[0] = SOH; xbuf[1] = 0;
					switch (c) {
					case NAK:		/* Start in sum mode */
						Xmode = 1;
						c = ACK;
						break;
					case 'C':		/* Start in crc mode */
						Xmode = 2;
						c = ACK;
						break;
					default :		/* Invalid response (ignore it) */
						c = 0;
					}
				}
				if (c == NAK || c == ACK) {
					if (c == ACK) {
						if (xbuf[0] == EOT) {	/* ACK to EOT (transmission completed) */
							stop_transmisson();
							xsize = 0;
						} else {
							ReadFile(hTransmit, &xbuf[3], 128, &nc, 0);	/* Read next data block */
							FilePtr += nc;
							if (nc) {	/* Next data avaiable */
								xbuf[1]++; xbuf[2] = ~xbuf[1];					/* Sequense number */
								memset(&xbuf[3 + nc], 0, 128 - nc);				/* Padding */
								xsize = 3 + create_sum(&xbuf[3], 128, Xmode);	/* Packet size (header+data+bcc) */
							} else {	/* No data to send */
								xbuf[0] = EOT;
								xsize = 1;
							}
						}
					}
					memcpy(Txb, xbuf, xsize);	/* Request to send the data packet */
					nTxb = xsize;
					set_title();
				}
			}
		}
	}

	kcmd = 0; nchr = 0;
	for (;;) {
		PeekConsoleInputW(hKey, &ir, 1, &n);	/* Test key event */
		if (n == 0) break;						/* No key event? */
		ReadConsoleInputW(hKey, &ir, 1, &n);	/* Read a key event */
		if (ir.EventType != KEY_EVENT) break;
		if (ir.Event.KeyEvent.bKeyDown == FALSE) {
			if (ir.Event.KeyEvent.wVirtualKeyCode == VK_MENU) {	/* Alt key up? */
				if (!AutoXmit && dc && !nTxb) {	/* End of Alt+Num sequence? */
					Txb[nchr++] = (BYTE)val;	/* Put input character */
				}
				dc = val = 0;	/* Clear Alt+Num sequence */
			}
			break;
		}
		c = ir.Event.KeyEvent.wVirtualKeyCode;
		if (AutoXmit) {	/* Ignore any function key if auto transmission is in progress */
			if (c == VK_ESCAPE) kcmd = KCMD_STOP;	/* Stop transmission? */
			continue;
		}
		if (ir.Event.KeyEvent.dwControlKeyState & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED) ) {	/* With Alt key down? */
			if (c >= VK_NUMPAD0 && c <= VK_NUMPAD9) {	/* Alt+Num? */
				val = (val % 100) * 10 + (c - VK_NUMPAD0);	/* Get a decimal digit */
				dc = 1;		/* Alt+Num sequense */
			} else {
				dc = val = 0;
				switch (c) {
					case 'X':	/* Alt+X */
						kcmd = KCMD_EXIT;
						break;
					case 'L':	/* Alt+L */
						kcmd = KCMD_SWLOG;
						break;
					case 'B':	/* Alt+B */
						kcmd = KCMD_BREAK;
						break;
					case 'H':	/* Alt+H */
						kcmd = KCMD_HANG;
						break;
					case 'V':	/* Alt+V */
						kcmd = KCMD_VIEW;
						break;
					case 'T':	/* Alt+T */
						kcmd = KCMD_BINARY;
						break;
					case 'Y':	/* Alt+Y */
						kcmd = KCMD_XMODEM;
						break;
					case 'P':	/* Alt+P */
						kcmd = KCMD_SWITCH;
						break;
					case VK_UP:	/* Alt+Up */
						kcmd = KCMD_BPSUP;
						break;
					case VK_DOWN:	/* Alt+Down */
						kcmd = KCMD_BPSDN;
						break;
					case VK_RIGHT:	/* Alt+Right */
						kcmd = KCMD_PORTUP;
						break;
					case VK_LEFT:	/* Alt+Left */
						kcmd = KCMD_PORTDN;
						break;
				}
			}
		} else {
			wc = ir.Event.KeyEvent.uChar.UnicodeChar;	/* Get the input character */
			if (wc && hComm != INVALID_HANDLE_VALUE) {
				for (n = 500; n && nTxb; n--) Sleep(1);
				if (n) {
					n = WideCharToMultiByte(CP_OEMCP, WC_NO_BEST_FIT_CHARS, &wc, 1, astr, sizeof astr, 0, 0);	/* Unicode to OEMCP */
					if (n >= 1) Txb[nchr++] = astr[0];	/* Put converted char */
					if (n >= 2) Txb[nchr++] = astr[1];	/* Put trailing byte if available */
				}
			}
			dc = val = 0;
		}
	}

	if (nchr) nTxb = nchr;

	return kcmd;
}




int main (int argc, char **argv)
{
	DWORD n;
	int cmd;


	/* Configure program */
	if (!load_cfg(argc, argv)) {
		printf(Usage1);
		printf(Usage2);
		return 3;
	}

	/* Get console handles */
	if ((hScreen = GetStdHandle(STD_OUTPUT_HANDLE)) == INVALID_HANDLE_VALUE) return 2;
	if ((hKey = GetStdHandle(STD_INPUT_HANDLE)) == INVALID_HANDLE_VALUE) return 2;
	GetConsoleScreenBufferInfo(hScreen, &ScreenInfo);
	SetConsoleMode(hKey, 0);

	/* Start backgrond thread */
	hRcvrThread = CreateThread(0, 0, RcvrThread, 0, 0, &n);
	if (hRcvrThread == INVALID_HANDLE_VALUE) {
		CloseHandle(hComm);
		return 2;
	}

	/* Open COM port first */
	open_port(0);
	if (hComm == INVALID_HANDLE_VALUE) {
		printf("COM%u is not available.\nChange port with Alt-Left/Right.\n", comPort);
	}

	GetCurrentDirectory(sizeof sOpenFile, sOpenFile);
	strcat(sOpenFile, (sOpenFile[strlen(sOpenFile) - 1] == '\\') ? "*.*" : "\\*.*");

	if (comHelp) printf(Usage2);

	for (;;) {
		do {
			Sleep(1);
			cmd = proc_key();
		} while (!cmd);

		switch (cmd) {
		case KCMD_EXIT:
			RcvrCmd = RCVR_EXIT;	/* Stop background thread */
			for (n = 1000; n && RcvrCmd; n--) Sleep(1);
			if (n && hComm != INVALID_HANDLE_VALUE) CloseHandle(hComm);
			if (hTransmit != INVALID_HANDLE_VALUE) CloseHandle(hTransmit);
			if (hLog != INVALID_HANDLE_VALUE) CloseHandle(hLog);
			return 0;

		case KCMD_SWLOG:
			switch_logging();
			break;

		case KCMD_VIEW:
			fDump = ~fDump;
			DumpOfs = 0;
			WriteConsole(hScreen, "\r\n", 2, &n, 0);
			if (hLog != INVALID_HANDLE_VALUE) WriteFile(hLog, "\r\n", 2, &n, 0);
			break;

		case KCMD_BINARY:
		case KCMD_XMODEM:
			start_transmisson(cmd);
			break;

		case KCMD_HANG:
		case KCMD_BREAK:
			RcvrCmd = cmd;
			break;

		case KCMD_STOP:
			stop_transmisson();
			break;

		case KCMD_BPSUP:
		case KCMD_BPSDN:
			change_bps(cmd);
			break;

		case KCMD_PORTUP:
		case KCMD_PORTDN:
		case KCMD_SWITCH:
			stop_transmisson();
			open_port(cmd);
			break;
		}
	}

}

