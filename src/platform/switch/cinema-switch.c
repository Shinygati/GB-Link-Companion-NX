/* Switch glue for mgba-cinema.nro. The tests are in the .nro's romfs, and the
 * results print over nxlink:
 *
 *   nxlink -s mgba-cinema.nro -b romfs:/cinema -v       software renderer
 *   nxlink -s mgba-cinema.nro -b romfs:/cinema -v -g    OpenGL ES renderer
 */
#include <switch.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <stdbool.h>
#include <stdio.h>

void userAppInit(void) {
	socketInitializeDefault();
	nxlinkStdio();
	// Print each result as it happens rather than when the app exits
	setvbuf(stdout, NULL, _IONBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);
	romfsInit();
}

void userAppExit(void) {
	romfsExit();
	socketExit();
}

static EGLDisplay s_display = EGL_NO_DISPLAY;
static EGLSurface s_surface = EGL_NO_SURFACE;
static EGLContext s_context = EGL_NO_CONTEXT;

bool CInemaGLInit(void) {
	s_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	if (s_display == EGL_NO_DISPLAY || !eglInitialize(s_display, NULL, NULL)) {
		return false;
	}
	eglBindAPI(EGL_OPENGL_ES_API);

	static const EGLint configAttributes[] = {
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
		EGL_NONE
	};
	EGLConfig config;
	EGLint numConfigs = 0;
	if (!eglChooseConfig(s_display, configAttributes, &config, 1, &numConfigs) || !numConfigs) {
		return false;
	}
	s_surface = eglCreateWindowSurface(s_display, config, nwindowGetDefault(), NULL);
	if (s_surface == EGL_NO_SURFACE) {
		return false;
	}
	static const EGLint contextAttributes[] = {
		EGL_CONTEXT_MAJOR_VERSION, 3,
		EGL_CONTEXT_MINOR_VERSION, 1,
		EGL_NONE
	};
	s_context = eglCreateContext(s_display, config, EGL_NO_CONTEXT, contextAttributes);
	if (s_context == EGL_NO_CONTEXT) {
		return false;
	}
	if (!eglMakeCurrent(s_display, s_surface, s_surface, s_context)) {
		return false;
	}
	printf("GL: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
	return true;
}

void CInemaGLDeinit(void) {
	if (s_display == EGL_NO_DISPLAY) {
		return;
	}
	eglMakeCurrent(s_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	if (s_context != EGL_NO_CONTEXT) {
		eglDestroyContext(s_display, s_context);
	}
	if (s_surface != EGL_NO_SURFACE) {
		eglDestroySurface(s_display, s_surface);
	}
	eglTerminate(s_display);
	s_display = EGL_NO_DISPLAY;
	s_surface = EGL_NO_SURFACE;
	s_context = EGL_NO_CONTEXT;
}
