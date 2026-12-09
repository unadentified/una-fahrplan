/**
 ******************************************************************************
 * @file    ModelListener.hpp
 * @brief   Events the Model raises towards the active screen.
 *
 * Every event has an empty default, so a screen overrides only what it actually
 * draws. That matters here because the app has two screens and neither wants to
 * implement the other's callbacks.
 ******************************************************************************
 */

#ifndef MODEL_LISTENER_HPP
#define MODEL_LISTENER_HPP

#include <cstdint>

class Model;

namespace fahrplan {
namespace Message {
struct Snapshot;
struct ListPage;
struct Status;
struct Detail;
struct Tracks;
}  // namespace Message
}  // namespace fahrplan

class ModelListener
{
public:
    ModelListener() : model(nullptr) {}
    virtual ~ModelListener() = default;

    void bind(Model* m) { model = m; }

    // --- Service -> GUI ---
    virtual void onSnapshot(const fahrplan::Message::Snapshot&) {}
    virtual void onListPage(const fahrplan::Message::ListPage&) {}
    virtual void onStatus(const fahrplan::Message::Status&) {}
    /// One talk in full. Empty (title[0] == '\0') when the request was past the end.
    virtual void onDetail(const fahrplan::Message::Detail&) {}
    /// A page of the track table arrived. Takes no argument on purpose: the message is
    /// released as soon as the handler returns, so a listener must not keep it. The
    /// accumulated table is on the Model, where it is copied.
    virtual void onTracks() {}
    /// The migration offer arrived (or was withdrawn): read `model->migrationPresent()`
    /// and the counts from the Model. No argument for the same reason as onTracks - the
    /// message is released the moment this returns.
    virtual void onMigrationOffer() {}

protected:
    Model* model;
};

#endif // MODEL_LISTENER_HPP
