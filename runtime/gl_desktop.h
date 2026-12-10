/* Declaracoes minimas de OpenGL 1.x de desktop, carregadas em tempo de execucao (sem depender de GL/gl.h).
   Os nomes "f" do GLES (glOrthof etc.) viram adaptadores. So usado com -DRT_DESKTOP_GL. */
#pragma once
#include <stddef.h>
typedef unsigned int GLenum, GLuint, GLbitfield; typedef int GLint, GLsizei; typedef float GLfloat; typedef double GLdouble;
typedef unsigned char GLubyte, GLboolean; typedef void GLvoid;
extern void *disp_getproc(const char *);
#define GLLIST(X) \
 X(void,glEnable,(GLenum)) X(void,glDisable,(GLenum)) X(void,glEnableClientState,(GLenum)) X(void,glDisableClientState,(GLenum)) \
 X(void,glCullFace,(GLenum)) X(void,glFrontFace,(GLenum)) X(void,glDepthFunc,(GLenum)) X(void,glMatrixMode,(GLenum)) \
 X(void,glClear,(GLbitfield)) X(void,glShadeModel,(GLenum)) X(void,glDepthMask,(GLboolean)) X(void,glBindTexture,(GLenum,GLuint)) \
 X(void,glBlendFunc,(GLenum,GLenum)) X(void,glAlphaFunc,(GLenum,GLfloat)) X(void,glHint,(GLenum,GLenum)) \
 X(void,glColorMask,(GLboolean,GLboolean,GLboolean,GLboolean)) X(void,glClearColor,(GLfloat,GLfloat,GLfloat,GLfloat)) \
 X(void,glClearDepth,(GLdouble)) X(void,glDepthRange,(GLdouble,GLdouble)) X(void,glColor4f,(GLfloat,GLfloat,GLfloat,GLfloat)) \
 X(void,glColor4ub,(GLubyte,GLubyte,GLubyte,GLubyte)) X(void,glFogf,(GLenum,GLfloat)) X(void,glFogfv,(GLenum,const GLfloat*)) \
 X(void,glLineWidth,(GLfloat)) X(void,glPointSize,(GLfloat)) X(void,glLoadIdentity,(void)) X(void,glPushMatrix,(void)) X(void,glPopMatrix,(void)) \
 X(void,glLoadMatrixf,(const GLfloat*)) X(void,glMultMatrixf,(const GLfloat*)) \
 X(void,glOrtho,(GLdouble,GLdouble,GLdouble,GLdouble,GLdouble,GLdouble)) X(void,glFrustum,(GLdouble,GLdouble,GLdouble,GLdouble,GLdouble,GLdouble)) \
 X(void,glRotatef,(GLfloat,GLfloat,GLfloat,GLfloat)) X(void,glScalef,(GLfloat,GLfloat,GLfloat)) X(void,glTranslatef,(GLfloat,GLfloat,GLfloat)) \
 X(void,glScissor,(GLint,GLint,GLsizei,GLsizei)) X(void,glViewport,(GLint,GLint,GLsizei,GLsizei)) X(void,glPixelStorei,(GLenum,GLint)) \
 X(void,glTexEnvf,(GLenum,GLenum,GLfloat)) X(void,glTexEnvi,(GLenum,GLenum,GLint)) X(void,glTexEnvfv,(GLenum,GLenum,const GLfloat*)) \
 X(void,glTexParameterf,(GLenum,GLenum,GLfloat)) X(void,glTexParameteri,(GLenum,GLenum,GLint)) \
 X(void,glVertexPointer,(GLint,GLenum,GLsizei,const void*)) X(void,glColorPointer,(GLint,GLenum,GLsizei,const void*)) \
 X(void,glTexCoordPointer,(GLint,GLenum,GLsizei,const void*)) X(void,glNormalPointer,(GLenum,GLsizei,const void*)) \
 X(void,glDrawArrays,(GLenum,GLint,GLsizei)) X(void,glDrawElements,(GLenum,GLsizei,GLenum,const void*)) \
 X(void,glGenTextures,(GLsizei,GLuint*)) X(void,glDeleteTextures,(GLsizei,const GLuint*)) \
 X(void,glTexImage2D,(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)) \
 X(void,glTexSubImage2D,(GLenum,GLint,GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,const void*)) \
 X(void,glReadPixels,(GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,void*)) X(void,glGetIntegerv,(GLenum,GLint*)) X(void,glFlush,(void)) \
 X(void,glActiveTexture,(GLenum)) X(void,glClientActiveTexture,(GLenum)) \
 X(void,glGenFramebuffers,(GLsizei,GLuint*)) X(void,glBindFramebuffer,(GLenum,GLuint)) X(void,glFramebufferTexture2D,(GLenum,GLenum,GLenum,GLuint,GLint)) \
 X(void,glGenRenderbuffers,(GLsizei,GLuint*)) X(void,glBindRenderbuffer,(GLenum,GLuint)) X(void,glRenderbufferStorage,(GLenum,GLenum,GLsizei,GLsizei)) \
 X(void,glFramebufferRenderbuffer,(GLenum,GLenum,GLenum,GLuint)) X(GLenum,glCheckFramebufferStatus,(GLenum)) \
 X(void,glPushAttrib,(GLbitfield)) X(void,glPopAttrib,(void)) X(void,glPushClientAttrib,(GLbitfield)) X(void,glPopClientAttrib,(void)) \
 X(void,glBegin,(GLenum)) X(void,glEnd,(void)) X(void,glVertex2f,(GLfloat,GLfloat)) X(void,glTexCoord2f,(GLfloat,GLfloat))
#define X(r, n, a) static r (*n) a;
GLLIST(X)
#undef X
static void gl_load_all(void) {
#define X(r, n, a) n = (r (*) a)disp_getproc(#n);
  GLLIST(X)
#undef X
  if (!glActiveTexture) glActiveTexture = (void (*)(GLenum))disp_getproc("glActiveTextureARB");
  if (!glGenFramebuffers) { glGenFramebuffers = (void (*)(GLsizei, GLuint *))disp_getproc("glGenFramebuffersEXT"); glBindFramebuffer = (void (*)(GLenum, GLuint))disp_getproc("glBindFramebufferEXT");
    glFramebufferTexture2D = (void (*)(GLenum, GLenum, GLenum, GLuint, GLint))disp_getproc("glFramebufferTexture2DEXT"); glGenRenderbuffers = (void (*)(GLsizei, GLuint *))disp_getproc("glGenRenderbuffersEXT");
    glBindRenderbuffer = (void (*)(GLenum, GLuint))disp_getproc("glBindRenderbufferEXT"); glRenderbufferStorage = (void (*)(GLenum, GLenum, GLsizei, GLsizei))disp_getproc("glRenderbufferStorageEXT");
    glFramebufferRenderbuffer = (void (*)(GLenum, GLenum, GLenum, GLuint))disp_getproc("glFramebufferRenderbufferEXT"); glCheckFramebufferStatus = (GLenum (*)(GLenum))disp_getproc("glCheckFramebufferStatusEXT"); }
  if (!glClientActiveTexture) glClientActiveTexture = (void (*)(GLenum))disp_getproc("glClientActiveTextureARB");
}
/* nomes do OpenGL ES -> desktop */
static void glOrthof(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f) { glOrtho(l, r, b, t, n, f); }
static void glFrustumf(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f) { glFrustum(l, r, b, t, n, f); }
static void glClearDepthf(GLfloat d) { glClearDepth(d); }
static void glDepthRangef(GLfloat a, GLfloat b) { glDepthRange(a, b); }
