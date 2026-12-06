// GPL-2.0-or-later. Static stack compensation; no detector or gain follower.
// Included inside Engine. groupOutput is the member sum divided by stack size.
  static float stackCompensation(int count){
    return count<=1?1.f:count==2?1.41421356237f:count==4?2.f:2.82842712475f;
  }
  float normalizeGroup(int,float average)const{return average*stackCompensation(groupSize);}
