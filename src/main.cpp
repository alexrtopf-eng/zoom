#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCMouseDispatcher.hpp>

using namespace geode::prelude;

// Child of the PauseLayer, so it only exists while paused in a level.
// Zooms the PlayLayer's object layer around the cursor, smoothly, with no limit.
//
// Each scroll tick is a small zoom applied around the cursor's CURRENT position and
// composed onto the existing view, so moving the mouse never snaps or zooms out;
// it just keeps zooming deeper wherever the cursor is.
class ZoomAnimator : public CCNode {
protected:
    Ref<CCNode> m_layer;
    CCPoint m_basePos;
    float m_baseScale = 1.f;

    CCPoint m_curPos, m_tgtPos;
    float m_curScale = 1.f, m_tgtScale = 1.f;

    bool init(CCNode* layer) {
        if (!CCNode::init()) return false;
        m_layer = layer;
        m_basePos = m_curPos = m_tgtPos = layer->getPosition();
        m_baseScale = m_curScale = m_tgtScale = layer->getScale();
        this->setID("zoom-animator"_spr);
        this->scheduleUpdate();
        return true;
    }

    void apply() {
        if (!m_layer) return;
        m_layer->setScale(m_curScale);
        m_layer->setPosition(m_curPos);
    }

    bool atBase() const {
        return m_tgtScale <= m_baseScale && m_curScale <= m_baseScale * 1.0005f;
    }

    void update(float dt) override {
        float k = 1.f - std::exp(-dt * 14.f);
        m_curScale += (m_tgtScale - m_curScale) * k;
        m_curPos.x += (m_tgtPos.x - m_curPos.x) * k;
        m_curPos.y += (m_tgtPos.y - m_curPos.y) * k;

        // finish the animation exactly when we are close enough
        if (std::abs(m_tgtScale - m_curScale) < m_baseScale * 0.0005f &&
            std::abs(m_tgtPos.x - m_curPos.x) < 0.05f &&
            std::abs(m_tgtPos.y - m_curPos.y) < 0.05f) {
            m_curScale = m_tgtScale;
            m_curPos = m_tgtPos;
        }
        this->apply();

        // hide the pause menu while zoomed, bring it back once fully zoomed out
        if (auto pause = this->getParent()) {
            pause->setVisible(this->atBase());
        }
    }

    void onExit() override {
        // restore the camera when the pause layer goes away (resume/restart/quit)
        m_curScale = m_baseScale;
        m_curPos = m_basePos;
        this->apply();
        CCNode::onExit();
    }

public:
    static ZoomAnimator* create(CCNode* layer) {
        auto ret = new ZoomAnimator();
        if (ret && ret->init(layer)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void step(bool zoomIn) {
        if (!m_layer || !m_layer->getParent()) return;
        constexpr float F = 1.08f; // small step per wheel tick
        float f = zoomIn ? F : 1.f / F;

        // cursor position in the object layer's parent space
        CCPoint c = m_layer->getParent()->convertToNodeSpace(getMousePos());

        float newScale = m_tgtScale * f;
        if (newScale <= m_baseScale) {
            // fully zoomed out: glide back to the original view
            m_tgtScale = m_baseScale;
            m_tgtPos = m_basePos;
            return;
        }
        m_tgtScale = newScale;
        m_tgtPos = ccp(
            c.x + (m_tgtPos.x - c.x) * f,
            c.y + (m_tgtPos.y - c.y) * f
        );
    }
};

class $modify(ZoomPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (auto pl = PlayLayer::get()) {
            if (pl->m_objectLayer) {
                if (auto anim = ZoomAnimator::create(pl->m_objectLayer)) {
                    this->addChild(anim);
                }
            }
        }
    }
};

class $modify(ZoomMouseDispatcher, CCMouseDispatcher) {
    bool dispatchScrollMSG(float y, float x) {
        if (y == 0.f || !PlayLayer::get()) {
            return CCMouseDispatcher::dispatchScrollMSG(y, x);
        }
        auto scene = CCDirector::get()->getRunningScene();
        if (!scene) return CCMouseDispatcher::dispatchScrollMSG(y, x);

        auto pause = scene->getChildByType<PauseLayer>(0);
        if (!pause) return CCMouseDispatcher::dispatchScrollMSG(y, x);

        auto anim = pause->getChildByType<ZoomAnimator>(0);
        if (!anim) return CCMouseDispatcher::dispatchScrollMSG(y, x);

        bool invert = Mod::get()->getSettingValue<bool>("invert-scroll");
        // in GD's scroll events, negative y is wheel-up
        bool zoomIn = (y < 0.f) != invert;
        anim->step(zoomIn);
        return true; // swallow the scroll
    }
};
