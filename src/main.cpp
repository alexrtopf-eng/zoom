#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCMouseDispatcher.hpp>

using namespace geode::prelude;

// Child of the PauseLayer, so it only exists while paused in a level.
// Zooms the whole PlayLayer around the cursor, smoothly, with no limit.
//
// Each scroll tick is a small zoom applied around the cursor's CURRENT position and
// composed onto the existing view, so moving the mouse never snaps or zooms out.
//
// Note: a cocos node scales around its anchor point, not around its position.
// So we track the "pivot" (where the anchor point sits in the parent), and zoom that.
class ZoomAnimator : public CCNode {
protected:
    Ref<CCNode> m_layer;
    CCPoint m_offset;        // pivot = position + m_offset
    CCPoint m_basePivot;
    float m_baseScale = 1.f;

    CCPoint m_curPivot, m_tgtPivot;
    float m_curScale = 1.f, m_tgtScale = 1.f;

    bool init(CCNode* layer) {
        if (!CCNode::init()) return false;
        m_layer = layer;
        m_offset = layer->isIgnoreAnchorPointForPosition()
            ? layer->getAnchorPointInPoints()
            : CCPointZero;
        auto pos = layer->getPosition();
        m_basePivot = m_curPivot = m_tgtPivot = ccp(pos.x + m_offset.x, pos.y + m_offset.y);
        m_baseScale = m_curScale = m_tgtScale = layer->getScale();
        this->setID("zoom-animator"_spr);
        this->scheduleUpdate();
        return true;
    }

    void apply() {
        if (!m_layer) return;
        m_layer->setScale(m_curScale);
        m_layer->setPosition(ccp(m_curPivot.x - m_offset.x, m_curPivot.y - m_offset.y));
    }

    bool atBase() const {
        return m_tgtScale <= m_baseScale && m_curScale <= m_baseScale * 1.0005f;
    }

    void update(float dt) override {
        float k = 1.f - std::exp(-dt * 14.f);
        m_curScale += (m_tgtScale - m_curScale) * k;
        m_curPivot.x += (m_tgtPivot.x - m_curPivot.x) * k;
        m_curPivot.y += (m_tgtPivot.y - m_curPivot.y) * k;

        // finish the animation exactly when we are close enough
        if (std::abs(m_tgtScale - m_curScale) < m_baseScale * 0.0005f &&
            std::abs(m_tgtPivot.x - m_curPivot.x) < 0.05f &&
            std::abs(m_tgtPivot.y - m_curPivot.y) < 0.05f) {
            m_curScale = m_tgtScale;
            m_curPivot = m_tgtPivot;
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
        m_curPivot = m_basePivot;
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

        // cursor position in the layer's parent space
        CCPoint c = m_layer->getParent()->convertToNodeSpace(getMousePos());

        float newScale = m_tgtScale * f;
        if (newScale <= m_baseScale * 1.0005f) {
            // fully zoomed out: exactly the original view
            m_tgtScale = m_baseScale;
            m_tgtPivot = m_basePivot;
            return;
        }
        m_tgtScale = newScale;

        // zoom around the cursor, same for zooming in and out
        CCPoint q = ccp(
            c.x + (m_tgtPivot.x - c.x) * f,
            c.y + (m_tgtPivot.y - c.y) * f
        );

        // keep the zoomed view covering the whole screen, so zooming out never
        // shows empty edges and lands exactly on the original view at 1x
        float z = newScale / m_baseScale;
        auto win = CCDirector::get()->getWinSize();
        q.x = std::clamp(q.x, z * m_basePivot.x + win.width * (1.f - z), z * m_basePivot.x);
        q.y = std::clamp(q.y, z * m_basePivot.y + win.height * (1.f - z), z * m_basePivot.y);
        m_tgtPivot = q;
    }
};

class $modify(ZoomPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // zoom the whole PlayLayer (background, ground, player, objects)
        if (auto pl = PlayLayer::get()) {
            if (auto anim = ZoomAnimator::create(pl)) {
                this->addChild(anim);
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
