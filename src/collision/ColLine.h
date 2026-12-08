#ifndef __GTA_COLLINE_H__
#define __GTA_COLLINE_H__

struct CColLine {
  // NB: each endpoint occupies 16 bytes, vector plus pad
  CVector p0;
  int pad0;
  CVector p1;
  int pad1;

  CColLine(void) {};
  CColLine(const CVector &p0, const CVector &p1) {
    this->p0 = p0;
    this->p1 = p1;
  };
  void Set(const CVector &p0, const CVector &p1);
};

#endif // __GTA_COLLINE_H__
