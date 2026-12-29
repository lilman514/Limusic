// SPDX-License-Identifier: AGPL-3.0-or-later
// Standalone C++20 checks using the same Qt Core headers as the mix worker.
#include "dj_reply.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace limusic;
using namespace limusic::layers;

void expect(bool ok, const char *reason) {
    if (!ok) {
        std::fprintf(stderr,"FAIL %s\n",reason);
        std::exit(1);
    }
}

// The planner sees isolated activity only. No audio is played or saved.
void phrase(Audio &voice, double start, double end, float amplitude=.09f) {
    for (int i=int(std::lround(start*rate)); i<int(std::lround(end*rate)); ++i) {
        const float v=amplitude*float(std::sin(i*.065));
        voice[i]={v,v};
    }
}

struct Probe {
    Audio a=Audio(10*rate,{.24f,.24f}), b=a;
    Audio left=Audio(a.size()), right=left;
    Blend plan;
    double center=4.;

    Probe() {
        plan.duration=plan.leftSpan=plan.rightSpan=10.;
        plan.beats=20;
        phrase(left,0.,2.);
        phrase(left,3.6,4.65);
        phrase(right,2.35,3.15);
        phrase(right,5.3,9.);
    }

    template<class Words>
    Reply select(Words words) const {
        return findReply(a,b,left,right,plan,.1,9.9,center,.5,4.85,4.95,words);
    }

    Reply plain() const {
        return select([](double,double){ return 0; });
    }

    void reject(const char *reason) const {
        for (int hint : {0,1,2}) {
            const auto r=select([hint](double,double){ return hint; });
            expect(!r.strength && !r.wordplay && !r.from && !r.to,reason);
        }
    }

    void verify(double onset, double release, int beats) const {
        const auto result=select([&](double call,double source) {
            expect(std::abs(call-2.)<.011,"wrong call end");
            expect(std::abs(source-onset)<.011,"word match must use the original B onset");
            return 2;
        });
        const auto audio=plain();
        expect(audio.strength>0. && audio.strength<=1. && !audio.wordplay,"no audio evidence");
        expect(result.strength==audio.strength && result.wordplay==2,"hint changed audio confidence");
        expect(result.source==audio.source && result.from==audio.from && result.to==audio.to,
               "hint moved the only valid phrase");
        expect(std::abs(result.source-result.from-.5*beats)<1./rate,"off-grid anticipation");
        expect(result.from>2. && result.to<3.6,"answer collides with A");
        const double pre=onset-result.source, post=result.source+result.to-result.from-release;
        expect(pre>=.029 && pre<=.061 && post>=.029 && post<=.061,"missing silent guards");
    }
};

void positions() {
    Probe p;
    p.verify(2.35,3.15,0);
    p.right.assign(p.b.size(),{});
    phrase(p.right,3.35,3.95);
    phrase(p.right,5.3,9.);
    p.verify(3.35,3.95,2);
    p.right.assign(p.b.size(),{});
    phrase(p.right,4.35,4.84);
    phrase(p.right,5.3,9.);
    p.verify(4.35,4.84,4);
    p.right.assign(p.b.size(),{});
    phrase(p.right,6.35,7.15);
    p.verify(6.35,7.15,8);
    p.plan.tempoRamp=true;
    p.plan.leftSpan=10.3;
    p.plan.rightSpan=9.7;
    p.reject("anticipated phrase drifts across tempo ramp");
}

void wordTie() {
    Probe p;
    p.center=2.8;
    p.right.assign(p.b.size(),{});
    phrase(p.right,2.16,2.60);
    phrase(p.right,3.00,3.44);
    phrase(p.right,5.3,9.);
    const auto first=p.select([](double,double t){return t<2.8 ? 1 : 0;});
    const auto last=p.select([](double,double t){return t>2.8 ? 1 : 0;});
    expect(first.strength && last.strength && first.to<2.8 && last.from>2.8,
           "word tie must prefer the matching complete line");
}

void unsafeEdges() {
    Probe p;
    phrase(p.left,2.,3.6);
    p.reject("unbroken A vocal");
    p.left.assign(p.a.size(),{});
    phrase(p.left,.8,2.);
    p.reject("no A return");
    phrase(p.left,2.18,4.65);
    p.reject("short breath inside A");
    p.left.assign(p.a.size(),{});
    phrase(p.left,3.6,4.65);
    p.reject("no A call");

    Probe q;
    q.right.assign(q.b.size(),{});
    phrase(q.right,2.35,3.15);
    q.reject("no subsequent B entry");
    phrase(q.right,3.15,6.6);
    q.reject("B line crosses the final vocal gate");
    q.right.assign(q.b.size(),{});
    phrase(q.right,6.35,10.);
    q.reject("B phrase runs off the right edge");
}

void falseEvidence() {
    Probe p;
    p.right.assign(p.b.size(),{});
    phrase(p.right,5.3,9.);
    phrase(p.right,2.35,3.15,.018f);
    p.reject("weak bleed inside A rest");
    phrase(p.right,2.35,2.46);
    p.reject("brief interjection");
    for (double t : {2.35,2.55,2.75,2.95}) phrase(p.right,t,t+.04);
    p.reject("sparse percussion in B stem");
}

void dryContinuation() {
    Probe p;
    p.plan.duration=p.plan.leftSpan=p.plan.rightSpan=5.;
    p.plan.beats=10;
    const int keep=513*rate/100;
    Audio tail(p.b.begin()+keep,p.b.begin()+8*rate);
    p.b.resize(keep);
    p.a.resize(keep);
    p.left.resize(keep);
    p.right.resize(8*rate);
    p.reject("unpaired vocal data cannot verify the incoming entry");
    ReplyEvidence check;
    auto solve=[&](int hint) {
        return findReply(p.a,p.b,p.left,p.right,p.plan,.1,4.9,4.,.5,4.85,4.95,
                         [hint](double,double){return hint;},tail,&check);
    };
    const auto natural=solve(0), linked=solve(1);
    expect(natural.strength>0 && !natural.wordplay && linked.wordplay==1 &&
           natural.from==linked.from && natural.to==linked.to, "missing natural reply with 180 ms dry return");
    expect(check.afterGate>3. && check.gaps==1 && natural.to<4.85 &&
           natural.source+natural.to-natural.from<4.9, "lookahead leaked into insert");
    const auto original=p.right;
    phrase(p.right,5.3,8.,.9f);
    const auto louder=solve(0);
    expect(louder.strength==natural.strength && louder.from==natural.from &&
           louder.source==natural.source, "loud continuation changed the earlier insert");
    p.right.resize(keep);
    expect(!solve(2).strength && std::abs(check.afterGate-.18)<.00001,
           "unpaired dry tail");
    p.right=original;
    phrase(p.right,4.6,5.35);
    expect(!solve(2).strength, "vocal already active across gate");
    p.right=original;
    p.right.assign(8*rate,{});
    phrase(p.right,5.3,5.95);
    expect(!solve(1).strength, "borrowed a line from outside the mix");
    p.right=original;
    tail.resize(rate/8);
    expect(!solve(2).strength, "short continuation invented an entry");
}

void lookahead() {
    Probe p;
    p.left.resize(12*rate);
    p.right.resize(12*rate);
    p.verify(2.35,3.15,0);
    p.right.assign(12*rate,{});
    phrase(p.right,2.35,3.15);
    phrase(p.right,10.5,11.5);
    p.reject("unrendered lookahead supplied a singer");
    p.left.clear();
    p.reject("absent vocal stem");
}
} // namespace

int main() {
    positions();
    wordTie();
    unsafeEdges();
    falseEvidence();
    lookahead();
    dryContinuation();
    std::puts("PASS natural reply, beat-aligned previews, word ties, unsafe gaps, bleed and lookahead");
}
