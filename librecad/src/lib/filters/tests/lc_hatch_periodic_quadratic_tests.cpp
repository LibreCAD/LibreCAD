/* Regression tests for exact uniform quadratic hatch boundary conversion. */
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <boost/multiprecision/cpp_int.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <filesystem>
#include <string>
#include <memory>
#include <vector>
#include "drw_entities.h"
#include "lc_filtertestsupport.h"
#include "lc_splinepoints.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_hatch.h"
#include "rs_spline.h"
#ifdef DWGSUPPORT
#include "lc_drwnullinterface.h"
#include "libdwgr.h"
#endif
namespace {
DRW_Spline wrappedHatchSource(int n=4) {
    DRW_Spline s; s.degree=2; s.flags=2;
    for (int i=0;i<n;++i) {const double a=6.2831853071795864769*i/n;
      s.controllist.push_back(std::make_shared<DRW_Coord>(20*std::cos(a)+.13*i,11*std::sin(a)+.07*i,0.));}
    s.controllist.push_back(std::make_shared<DRW_Coord>(*s.controllist[0]));
    s.controllist.push_back(std::make_shared<DRW_Coord>(*s.controllist[1]));
    for(int i=0;i<n+5;++i) s.knotslist.push_back(double(i));
    s.ncontrol=static_cast<int>(s.controllist.size()); s.nknots=static_cast<int>(s.knotslist.size());
    return s;
}
std::unique_ptr<LC_SplinePoints> importHatchEdge(const DRW_Spline& source) {
    return std::unique_ptr<LC_SplinePoints>{RS_FilterDXFRW::buildHatchSplineEdge(nullptr,&source)};
}
struct RawQuadratic { std::vector<RS_Vector> points; std::vector<double> knots; bool periodic=false; bool rational=false; };
RawQuadratic rawHatchDxf(const std::filesystem::path& path) {
    const auto records=lc::test::dxfRecords(path,"HATCH"); REQUIRE(records.size()==1);
    const auto& r=records.front(); REQUIRE(r.own(72)==std::vector<std::string>{"4"});
    const auto xs=r.own(10),ys=r.own(20); REQUIRE(xs.size()==ys.size()); REQUIRE(xs.size()>=2);
    RawQuadratic out; for(size_t i=1;i<xs.size();++i) out.points.emplace_back(std::stod(xs[i]),std::stod(ys[i]));
    for(const auto& value:r.own(40)) out.knots.push_back(std::stod(value));
    out.periodic=(r.own(74)==std::vector<std::string>{"1"});
    REQUIRE(r.own(73).size()==1); out.rational=(r.own(73)==std::vector<std::string>{"1"}); return out;
}
#ifdef DWGSUPPORT
class RawHatchCapture : public lc::test::NullDrwInterface {
public: void addHatch(const DRW_Hatch* h) override { if(h) hatches.push_back(*h); }
 std::vector<DRW_Hatch> hatches;
};
RawQuadratic rawHatchDwg(const std::filesystem::path& path) {
 RawHatchCapture capture; dwgR reader(path.string().c_str()); REQUIRE(reader.read(&capture,true));
 REQUIRE(capture.hatches.size()==1); REQUIRE(capture.hatches[0].looplist.size()==1);
 const auto& edges=capture.hatches[0].looplist[0]->objlist; REQUIRE(edges.size()==1);
 const auto* s=dynamic_cast<const DRW_Spline*>(edges[0].get()); REQUIRE(s);
 RawQuadratic out; out.periodic=(s->flags&2)!=0; out.rational=(s->flags&4)!=0; out.knots=s->knotslist;
 for(const auto& cp:s->controllist){REQUIRE(cp);out.points.emplace_back(cp->x,cp->y);} return out;
}
#endif
void checkLiteralPeriod(const RawQuadratic& raw, const LC_SplinePoints& source) {
    const auto n=source.getData().controlPoints.size(); REQUIRE(raw.periodic); REQUIRE_FALSE(raw.rational); REQUIRE(raw.points.size()==n+2); REQUIRE(raw.knots.size()==n+5);
    for(size_t i=0;i<raw.knots.size();++i) CHECK(raw.knots[i]==double(i));
    for(size_t i=0;i<2;++i) {CHECK(raw.points[n+i].x==raw.points[i].x); CHECK(raw.points[n+i].y==raw.points[i].y);}
    RS_SplineData data{2,false}; data.knotslist=raw.knots;
    for(const auto& p:raw.points){data.controlPoints.push_back(p);data.weights.push_back(1.);}
    RS_Spline asWritten(nullptr,data); double lo=0.,hi=0.; REQUIRE(asWritten.getParameterDomain(lo,hi)); CHECK(hi-lo==double(n));
    // Compute independent exact rational Bernstein samples from the authored
    // controls. Quadratic closed spans start/end at adjacent midpoints.
    // Quarter-span fractions are exactly representable in binary64.
    using Exact=boost::multiprecision::cpp_rational;
    const auto& control=source.getData().controlPoints;
    std::vector<RS_Vector> expected;
    for(size_t span=0;span<n;++span)for(double fraction:{0.,.25,.5,.75}) {
      const auto& previous=control[(span+n-1)%n]; const auto& current=control[span]; const auto& next=control[(span+1)%n];
      const Exact t(fraction), one=Exact(1)-t;
      const auto coordinate=[&](double a,double b,double c) {
        const Exact start=(Exact(a)+Exact(b))/2, end=(Exact(b)+Exact(c))/2;
        return (one*one*start+2*one*t*Exact(b)+t*t*end).convert_to<double>();
      };
      expected.emplace_back(coordinate(previous.x,current.x,next.x),coordinate(previous.y,current.y,next.y));
    }
    // Hatch loop normalization may reverse the curve and choose another
    // existing span as the seam. Compare the full period modulo those
    // transformations instead of assuming the authored parameter origin.
    double best=std::numeric_limits<double>::infinity(); int bestShift=-1,bestDirection=0;
    for (int direction : {1,-1}) for (size_t shift=0;shift<n;++shift) {
      double worst=0.; size_t sample=0;
      for(size_t span=0;span<n;++span)for(double fraction:{0.,.25,.5,.75}) {
        const double t=span+fraction;
        const double u=std::fmod(direction*t+double(shift)+double(n),double(n));
        const auto actual=asWritten.getPointAt(lo+u);
        REQUIRE(actual.valid); REQUIRE(std::isfinite(actual.x)); REQUIRE(std::isfinite(actual.y));
        const double distance=actual.distanceTo(expected[sample++]); REQUIRE(std::isfinite(distance));
        worst=std::max(worst,distance);
      }
      if(worst<best) {best=worst;bestShift=static_cast<int>(shift);bestDirection=direction;}
    }
    double coordinateScale=1.;
    for(const auto& point:control)
      coordinateScale=std::max({coordinateScale,std::abs(point.x),std::abs(point.y)});
    const double ulp=std::nextafter(coordinateScale,std::numeric_limits<double>::infinity())-coordinateScale;
    // This test allows 16 ulps for evaluating and normalizing the file data,
    // with a 1e-9 absolute floor for the small-coordinate fixtures. It is a
    // regression threshold, not a general proof of transform error.
    const double tolerance=std::max(1e-9,16*ulp);
    INFO("best phase "<<bestShift<<" orientation "<<bestDirection<<" tolerance "<<tolerance);
    CHECK(best<tolerance);
    auto start=asWritten.getPointAt(lo),end=asWritten.getPointAt(hi);
    CHECK(start.x==Catch::Approx(end.x).margin(tolerance)); CHECK(start.y==Catch::Approx(end.y).margin(tolerance));
}
}
TEST_CASE("canonical wrapped quadratic converts without the repeated net", "[hatch][spline][periodic-net][classification]") {
 const auto input=wrappedHatchSource(); auto result=importHatchEdge(input); REQUIRE(result);
 CHECK(result->isClosed()); REQUIRE(result->getData().controlPoints.size()==4);
 REQUIRE(input.controllist.size()==6); CHECK(input.flags==2); CHECK(input.knotslist==std::vector<double>{0,1,2,3,4,5,6,7,8});
 for (size_t i=0;i<4;++i) { CHECK(result->getData().controlPoints[i].x==input.controllist[(i+1)%4]->x); CHECK(result->getData().controlPoints[i].y==input.controllist[(i+1)%4]->y); }
 RS_SplineData srcData{2,false}; srcData.type=RS_SplineData::SplineType::WrappedClosed; srcData.knotslist=input.knotslist;
 for(const auto& cp:input.controllist) { srcData.controlPoints.emplace_back(cp->x,cp->y); srcData.weights.push_back(1.); }
 RS_Spline original(nullptr,srcData); double lo=0.,hi=0.; REQUIRE(original.getParameterDomain(lo,hi));
 for(int i=0;i<32;++i) {const double u=double(i)/32; auto expected=original.getPointAt(lo+(hi-lo)*u); LC_CurveJet jet;
   REQUIRE(result->tryEvaluateJet(std::fmod(4*u,4.),LC_CurveEvaluationSide::Interior,jet));
   CHECK(jet.point.x==Catch::Approx(expected.x).margin(1e-11)); CHECK(jet.point.y==Catch::Approx(expected.y).margin(1e-11)); }
}
TEST_CASE("other quadratic nets remain on the prior path", "[hatch][spline][periodic-net][classification]") {
 for (int mode=0;mode<20;++mode) {
  INFO("mode "<<mode); auto s=wrappedHatchSource();
  if(mode==0) s.flags=1;
  if(mode==1) {s.flags=6; s.weightlist={1.,4.,1.,1.,1.,4.};}
  if(mode==2) s.knotslist={0,1,2,4,5,6,7,9,10};
  if(mode==3) for(auto& k:s.knotslist) k/=8.;
  if(mode==4) s.controllist.back()->x=std::nextafter(60.,61.);
  if(mode==5) s.fitlist.push_back(std::make_shared<DRW_Coord>(0.,0.,0.));
  if(mode==6) s.weightlist.assign(6,1.);
  if(mode==7) s.knotslist.clear();
  if(mode==8) s.controllist[2].reset();
  if(mode==9) { s.controllist.resize(4); s.knotslist.resize(7); }
  if(mode==10) s.flags=10;
  if(mode==11) s.tgStart={1.,0.,0.};
  if(mode==12) s.nfit=1;
  if(mode==13) s.knotslist[3]=std::numeric_limits<double>::quiet_NaN();
  if(mode==14) s.controllist[0]->z=1.;
  if(mode==15) s.tgEnd={0.,1.,0.};
  if(mode==16) ++s.ncontrol;
  if(mode==17) ++s.nknots;
  if(mode==18) s.ncontrol=std::numeric_limits<int>::max();
  if(mode==19) s.nknots=std::numeric_limits<int>::max();
  const auto originalKnots=s.knotslist;
  std::vector<DRW_Coord> originalControls; for (const auto& cp:s.controllist) if(cp) originalControls.push_back(*cp);
  const auto originalCount=s.nfit; const auto originalEnd=s.tgEnd.y;
  const auto originalFlags=s.flags; const auto originalFit=s.fitlist.size();
  const auto originalWeight=s.weightlist; const auto originalStart=s.tgStart.x;
  auto result=importHatchEdge(s); REQUIRE(result);
  REQUIRE(result->getData().controlPoints.size()==(mode==8 ? 5 : mode==9 ? 4 : 6));
  std::size_t i=0; for (const auto& cp:s.controllist) if (cp) {
   CHECK(result->getData().controlPoints[i].x==cp->x); CHECK(result->getData().controlPoints[i].y==cp->y); ++i;
  }
  CHECK(s.flags==originalFlags); CHECK(s.fitlist.size()==originalFit); CHECK(s.weightlist==originalWeight); CHECK(s.tgStart.x==originalStart);
  CHECK(s.nfit==originalCount); CHECK(s.tgEnd.y==originalEnd); REQUIRE(s.knotslist.size()==originalKnots.size());
  for(std::size_t k=0;k<s.knotslist.size();++k) CHECK(std::memcmp(&s.knotslist[k],&originalKnots[k],sizeof(double))==0);
  i=0; for(const auto& cp:s.controllist) if(cp) { CHECK(cp->x==originalControls[i].x); CHECK(cp->y==originalControls[i].y); CHECK(cp->z==originalControls[i].z); ++i; }
 }
}
TEST_CASE("canonical periodic wraps preserve every span under cyclic order and reversal", "[hatch][spline][periodic-net][cycles]") {
 for (int n : {3,4,5,8,17}) for (int shift=0;shift<n;++shift) for(bool reverse : {false,true}) {
  INFO("controls "<<n<<" shift "<<shift<<" reverse "<<reverse);
  std::vector<DRW_Coord> controls; controls.reserve(n);
  for(int i=0;i<n;++i) { const double a=6.2831853071795864769*i/n;
   controls.emplace_back(20*std::cos(a)+.13*i,11*std::sin(a)+.07*i,0.); }
  std::rotate(controls.begin(),controls.begin()+shift,controls.end());
  if(reverse) std::reverse(controls.begin(),controls.end());
  DRW_Spline src; src.degree=2; src.flags=2;
  for(auto c:controls)src.controllist.push_back(std::make_shared<DRW_Coord>(c));
  src.controllist.push_back(std::make_shared<DRW_Coord>(controls[0]));
  src.controllist.push_back(std::make_shared<DRW_Coord>(controls[1]));
  for(int k=0;k<n+5;++k) src.knotslist.push_back(double(k));
  src.ncontrol=static_cast<int>(src.controllist.size()); src.nknots=static_cast<int>(src.knotslist.size());
  auto target=importHatchEdge(src); REQUIRE(target); REQUIRE(target->getData().controlPoints.size()==static_cast<std::size_t>(n));
  RS_SplineData data{2,false}; data.type=RS_SplineData::SplineType::WrappedClosed; data.knotslist=src.knotslist;
  for(const auto& c:src.controllist){data.controlPoints.emplace_back(c->x,c->y);data.weights.push_back(1.);}
  RS_Spline original(nullptr,data); double lo=0.,hi=0.; REQUIRE(original.getParameterDomain(lo,hi));
  CHECK(hi-lo==double(n));
  for(int span=0;span<n;++span) for(double fraction : {0.,.25,.5,.75}) {
   const double t=span+fraction; const auto expected=original.getPointAt(lo+t); LC_CurveJet got;
   REQUIRE(target->tryEvaluateJet(std::fmod(t,double(n)),LC_CurveEvaluationSide::Interior,got));
   CHECK(got.point.x==Catch::Approx(expected.x).margin(1e-10));
   CHECK(got.point.y==Catch::Approx(expected.y).margin(1e-10));
  }
 }
}

TEST_CASE("Authored closed spline-points hatch saves a true periodic quadratic", "[hatch][spline][periodic-net]") {
 REQUIRE(lc::test::ensureSettings()); lc::test::QuietLog quiet;
 std::vector<RS2::FormatType> formats{RS2::FormatDXFRW2018};
#ifdef DWGSUPPORT
 formats.push_back(RS2::FormatDWG2018);
#endif
 for(const auto format:formats) for(int n:{3,4,5,8}) {
  INFO("format "<<int(format)<<" controls "<<n);
  RS_Graphic doc;doc.initForNewDocument();
  auto* hatch=new RS_Hatch(&doc,RS_HatchData(true,1.,0.,QStringLiteral("SOLID")));
  auto* loop=new RS_EntityContainer(hatch); LC_SplinePointsData data{true,false};data.useControlPoints=true;
  for(int i=0;i<n;++i){const double a=6.2831853071795864769*i/n;data.controlPoints.emplace_back(20*std::cos(a),11*std::sin(a));}
  auto* source=new LC_SplinePoints(loop,data);loop->addEntity(source);hatch->addEntity(loop);doc.addEntity(hatch);hatch->update();
  REQUIRE(hatch->getUpdateError()==RS_Hatch::HATCH_OK);
  lc::test::OutputDirectory dir("hatch_periodic_"+std::to_string(int(format))+"_"+std::to_string(n));
  const bool dwg=format==RS2::FormatDWG2018;auto file=dir.file(dwg?"periodic.dwg":"periodic.dxf");
  REQUIRE(lc::test::exportDrawing(doc,file,format));
  RawQuadratic raw;
#ifdef DWGSUPPORT
  if(dwg) raw=rawHatchDwg(file); else
#endif
  raw=rawHatchDxf(file);
  checkLiteralPeriod(raw,*source);
 }
}

TEST_CASE("Periodic quadratic hatch keeps a closed literal net after a second save", "[hatch][spline][periodic-net][roundtrip]") {
 REQUIRE(lc::test::ensureSettings()); lc::test::QuietLog quiet;
 std::vector<RS2::FormatType> formats{RS2::FormatDXFRW2018};
#ifdef DWGSUPPORT
 formats.push_back(RS2::FormatDWG2018);
#endif
 for(const auto format:formats) {
  INFO("format "<<int(format)); const bool dwg=format==RS2::FormatDWG2018;
  RS_Graphic doc;doc.initForNewDocument();auto* h=new RS_Hatch(&doc,RS_HatchData(true,1.,0.,QStringLiteral("SOLID")));
  auto* loop=new RS_EntityContainer(h);auto* original=new RS_Spline(loop,RS_SplineData(2,false));
  for(auto p:{RS_Vector{0,0},RS_Vector{60,0},RS_Vector{60,40},RS_Vector{0,40}})original->addControlPoint(p,1.);
  original->setClosed(true);original->update();loop->addEntity(original);h->addEntity(loop);doc.addEntity(h);h->update();
  REQUIRE(h->getUpdateError()==RS_Hatch::HATCH_OK);
  lc::test::OutputDirectory dir("hatch_periodic_resave_"+std::to_string(int(format)));
  auto first=dir.file(dwg?"first.dwg":"first.dxf"),second=dir.file(dwg?"second.dwg":"second.dxf");
  REQUIRE(lc::test::exportDrawing(doc,first,format));
  RS_Graphic reopened;reopened.initForNewDocument(); REQUIRE(lc::test::importDrawing(reopened,first,dwg?RS2::FormatDWG:RS2::FormatDXFRW));
  RS_Hatch* hh=nullptr;for(auto* e:reopened)if(!hh)hh=dynamic_cast<RS_Hatch*>(e);REQUIRE(hh); REQUIRE(hh->getUpdateError()==RS_Hatch::HATCH_OK);
  LC_SplinePoints* imported=nullptr;
  for(auto* child:*hh) if(auto* c=dynamic_cast<RS_EntityContainer*>(child)) for(auto* e:*c) if(!imported) imported=dynamic_cast<LC_SplinePoints*>(e);
  REQUIRE(imported); REQUIRE(imported->getData().controlPoints.size()==4);
  REQUIRE(lc::test::exportDrawing(reopened,second,format)); RawQuadratic raw;
#ifdef DWGSUPPORT
  if(dwg)raw=rawHatchDwg(second);else
#endif
  raw=rawHatchDxf(second);
  checkLiteralPeriod(raw,*imported);
  RS_Graphic again;again.initForNewDocument(); REQUIRE(lc::test::importDrawing(again,second,dwg?RS2::FormatDWG:RS2::FormatDXFRW));
  RS_Hatch* final=nullptr;for(auto* e:again)if(!final)final=dynamic_cast<RS_Hatch*>(e);
  REQUIRE(final); CHECK(final->getUpdateError()==RS_Hatch::HATCH_OK);
  CHECK(final->getTotalArea()==Catch::Approx(hh->getTotalArea()).margin(1e-6));
 }
}

TEST_CASE("Open, fit-mode and nonplanar spline-points hatch paths remain unchanged", "[hatch][spline][periodic-net][fallback]") {
 REQUIRE(lc::test::ensureSettings()); lc::test::QuietLog quiet;
 for(int mode=0;mode<3;++mode) {
  INFO("mode "<<mode); RS_Graphic doc;doc.initForNewDocument();
  auto* hatch=new RS_Hatch(&doc,RS_HatchData(true,1.,0.,QStringLiteral("SOLID")));
  auto* loop=new RS_EntityContainer(hatch); LC_SplinePointsData data{mode!=0,false};
  const std::vector<RS_Vector> controls{{0.,0.},{60.,0.},{60.,40.},{0.,40.}};
  if(mode==0) {data.useControlPoints=true;data.controlPoints={{0.,0.},{30.,40.},{60.,0.}};}
  if(mode==1) {data.useControlPoints=false;data.splinePoints=controls;}
  if(mode==2) {data.useControlPoints=true;data.controlPoints=controls;data.controlPoints[1].z=1.;}
  auto* spline=new LC_SplinePoints(loop,data);loop->addEntity(spline);
  if(mode==0)loop->addEntity(new RS_Line(loop,{60.,0.},{0.,0.}));
  hatch->addEntity(loop);doc.addEntity(hatch);hatch->update(); REQUIRE(hatch->getUpdateError()==RS_Hatch::HATCH_OK);
  lc::test::OutputDirectory out("hatch_spline_fallback_"+std::to_string(mode));auto file=out.file("out.dxf");
  REQUIRE(lc::test::exportDrawing(doc,file,RS2::FormatDXFRW2018));
  const auto records=lc::test::dxfRecords(file,"HATCH"); REQUIRE(records.size()==1);
  const auto& r=records.front();
  if(mode==0) {CHECK(r.own(95)==std::vector<std::string>{"6"});CHECK(r.own(96)==std::vector<std::string>{"3"});CHECK(r.own(74)==std::vector<std::string>{"0"});}
  if(mode==1) {CHECK(r.own(95)==std::vector<std::string>{"0"});CHECK(r.own(96)==std::vector<std::string>{"0"});CHECK(r.own(74)==std::vector<std::string>{"1"});}
  if(mode==2) {CHECK(r.own(95)==std::vector<std::string>{"7"});CHECK(r.own(96)==std::vector<std::string>{"4"});CHECK(r.own(74)==std::vector<std::string>{"1"});}
 }
}

TEST_CASE("Invalid periodic spline-points hatches fail validation", "[hatch][spline][periodic-net][invalid]") {
 REQUIRE(lc::test::ensureSettings()); lc::test::QuietLog quiet;
 for(double invalid : {std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}) {
  INFO("invalid " << (std::isnan(invalid) ? "NaN" : "infinity"));
  RS_Graphic doc;doc.initForNewDocument(); auto* h=new RS_Hatch(&doc,RS_HatchData(true,1.,0.,QStringLiteral("SOLID")));
  auto* loop=new RS_EntityContainer(h);LC_SplinePointsData d{true,false};d.useControlPoints=true;
  d.controlPoints={{0.,0.},{60.,0.},{60.,40.},{0.,40.}};d.controlPoints[1].x=invalid;
  loop->addEntity(new LC_SplinePoints(loop,d));h->addEntity(loop);doc.addEntity(h);h->update();
  CHECK(h->getUpdateError()!=RS_Hatch::HATCH_OK);
 }
}
TEST_CASE("Closed crossing spline-points retains its written locus", "[hatch][spline][periodic-net][crossing]") {
 REQUIRE(lc::test::ensureSettings());lc::test::QuietLog quiet;
 RS_Graphic doc;doc.initForNewDocument();auto* hatch=new RS_Hatch(&doc,RS_HatchData(true,1.,0.,QStringLiteral("SOLID")));auto* loop=new RS_EntityContainer(hatch);
 LC_SplinePointsData data{true,false};data.useControlPoints=true;
 for(int i=0;i<5;++i){double a=6.2831853071795864769*((2*i)%5)/5.;data.controlPoints.emplace_back(20*std::cos(a),20*std::sin(a));}
 auto* src=new LC_SplinePoints(loop,data);loop->addEntity(src);hatch->addEntity(loop);doc.addEntity(hatch);hatch->update();
 REQUIRE(hatch->getUpdateError()==RS_Hatch::HATCH_OK);lc::test::OutputDirectory dir("hatch_periodic_selfcross");auto file=dir.file("out.dxf");
 REQUIRE(lc::test::exportDrawing(doc,file,RS2::FormatDXFRW2018));auto raw=rawHatchDxf(file);checkLiteralPeriod(raw,*src);
 RS_Graphic reopened;reopened.initForNewDocument();REQUIRE(lc::test::importDrawing(reopened,file,RS2::FormatDXFRW));
 RS_Hatch* restored=nullptr;for(auto* e:reopened)if(!restored)restored=dynamic_cast<RS_Hatch*>(e);
 REQUIRE(restored);CHECK(restored->getUpdateError()==RS_Hatch::HATCH_OK);
 CHECK(restored->getTotalArea()==Catch::Approx(hatch->getTotalArea()).margin(1e-6));
}

TEST_CASE("Periodic hatch export keeps its locus at a high origin and rotated pattern", "[hatch][spline][periodic-net][high-origin]") {
 REQUIRE(lc::test::ensureSettings());lc::test::QuietLog quiet;
 for(double angle : {0.,.37}) {
  INFO("hatch angle "<<angle);RS_Graphic doc;doc.initForNewDocument();
  auto* hatch=new RS_Hatch(&doc,RS_HatchData(true,1.,angle,QStringLiteral("SOLID")));
  auto* loop=new RS_EntityContainer(hatch);LC_SplinePointsData data{true,false};data.useControlPoints=true;
  data.controlPoints={{1e8,1e8},{1e8+60,1e8},{1e8+60,1e8+40},{1e8,1e8+40}};
  auto* src=new LC_SplinePoints(loop,data);loop->addEntity(src);hatch->addEntity(loop);doc.addEntity(hatch);hatch->update();
  REQUIRE(hatch->getUpdateError()==RS_Hatch::HATCH_OK);lc::test::OutputDirectory dir("hatch_periodic_high_origin");auto file=dir.file("out.dxf");
  REQUIRE(lc::test::exportDrawing(doc,file,RS2::FormatDXFRW2018));auto raw=rawHatchDxf(file);checkLiteralPeriod(raw,*src);
 }
}
