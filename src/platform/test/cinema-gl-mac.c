/* The GBA GL renderer draws into its own framebuffers, so CInema's GL mode
 * needs no window, only an offscreen context
 */
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <stdbool.h>
#include <stdio.h>

static CGLContextObj s_context = NULL;

bool CInemaGLInit(void) {
	CGLPixelFormatAttribute attributes[] = {
		kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute) kCGLOGLPVersion_3_2_Core,
		kCGLPFAAccelerated,
		(CGLPixelFormatAttribute) 0
	};
	CGLPixelFormatObj format = NULL;
	GLint formats = 0;
	if (CGLChoosePixelFormat(attributes, &format, &formats) != kCGLNoError || !format) {
		return false;
	}
	CGLError error = CGLCreateContext(format, NULL, &s_context);
	CGLDestroyPixelFormat(format);
	if (error != kCGLNoError || CGLSetCurrentContext(s_context) != kCGLNoError) {
		return false;
	}
	printf("GL: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
	return true;
}

void CInemaGLDeinit(void) {
	if (!s_context) {
		return;
	}
	CGLSetCurrentContext(NULL);
	CGLDestroyContext(s_context);
	s_context = NULL;
}
