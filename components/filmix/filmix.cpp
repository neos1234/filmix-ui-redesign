#include "filmix.h"
#include "filmix_ui.h"
#include "esphome/core/hal.h"

#include <algorithm>
#include <string>
#include <vector>

#include "esphome/core/log.h"

namespace esphome::filmix {

using tessera::Font;
namespace ui = tessera::ui;
using layout::Rect;

static const char *const TAG = "filmix";

class FilmixTile : public tessera::Tile {
 public:
  explicit FilmixTile(Filmix *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &context) override {
    tile_ = context.tile;
    title_ = ui::label(context.parent, Font::TITLE, theme::INK);
    lv_obj_set_width(title_, context.width);
    lv_obj_set_pos(title_, 0, 0);
    ui::set_text(title_, "Filmix");

    hint_ = ui::label(context.parent, Font::BODY, theme::MUTED);
    lv_obj_set_width(hint_, context.width);
    lv_obj_set_pos(hint_, 0, ui::line_height(Font::TITLE) + ui::px(5));
    ui::set_text(hint_, plugin_->text("tile_hint"));
  }

  void on_tap() override {
    ESP_LOGI(TAG, "Tile tap received: tile=%d plugin_id=%s", tile_, plugin_->plugin_id());
    tessera::open_card(plugin_->plugin_id(), "browse", "", tile_);
  }

  void on_theme() override {
    ui::set_color(title_, theme::INK);
    ui::set_color(hint_, theme::MUTED);
  }

 private:
  Filmix *plugin_;
  int tile_ = -1;
  lv_obj_t *title_{};
  lv_obj_t *hint_{};
};

class FilmixCard : public tessera::Card {
 public:
  explicit FilmixCard(Filmix *plugin) : plugin_(plugin) {}

  ~FilmixCard() override {
    if (plugin_->open_card_ == this) plugin_->open_card_ = nullptr;
  }

  void open(const tessera::CardContext &context) override {
    parent_ = context.parent;
    width_ = context.width;
    height_ = context.height;
    // Separate paint and label layers keep reused backgrounds behind every caption.
    ground_ = ui::block(parent_, theme::CARD);
    place(ground_, {0, 0, width_, height_});
    lv_obj_set_style_bg_opa(ground_, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(ground_, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(ground_, 0, LV_PART_MAIN);
    plugin_->open_card_ = this;
    note_ = tr("keyboard_hint");
    ESP_LOGI(TAG, "Opened Filmix %s, card %dx%d", plugin_->plugin_version(), width_, height_);
    discover();
    render();
  }

  void on_theme() override { if (parent_) render(); }

  bool on_back() override {
    if (picker_ != Picker::NONE) {
      picker_ = Picker::NONE;
      waiting_ = false;
    } else if (pending_ == Request::PLAY || pending_ == Request::TRANSPORT) {
      return true;
    } else if (page_ == Page::SEARCH && !request_) {
      return false;
    } else {
      cancel();
      if (page_ == Page::OPTIONS && !results_.empty()) {
        page_ = Page::RESULTS;
        note_ = tr("choose_result");
      } else {
        to_search(false);
      }
    }
    render();
    return true;
  }

  void on_tick(uint32_t) override {
    const uint32_t now = millis();
    bool changed = false;
    if (discovery_ && now - discovery_started_ > 37000u) {
      discovery_ = 0;
      if (waiting_ || page_ == Page::OPTIONS) {
        waiting_ = false;
        note_ = tr("timeout");
        changed = true;
      }
    }
    if (request_ && now - request_started_ > (pending_ == Request::PLAY ? 75000u : 37000u)) {
      cancel();
      note_ = tr("timeout");
      changed = true;
    }
    if (changed) render();
  }

  void on_tap() override {
    const auto p = tessera::tap_point();
    if (p.x < 0 || p.y < 0 || p.x >= width_ || p.y >= height_) return;
    for (size_t i = 0; i < hit_count_; ++i) {
      const auto hit = hits_[i];
      if (!hit.rect.contains(p.x, p.y)) continue;
      if (hit.action == Action::BACK) { on_back(); return; }
      if (request_ || waiting_) return;
      dispatch(hit.action, hit.value);
      render();
      return;
    }
  }

  void answer(JsonObjectConst message) {
    const uint32_t id = message["re"] | 0u;
    if (!id) return;
    const bool ok = message["ok"] | false;
    const auto result = message["result"].as<JsonObjectConst>();
    if (id == discovery_) {
      discovery_ = 0;
      std::vector<Device> devices;
      if (ok) {
        for (JsonObjectConst item : result["devices"].as<JsonArrayConst>()) {
          Device dev{item["id"] | "", item["name"] | "DLNA"};
          if (!dev.id.empty()) devices.push_back(dev);
        }
      }
      devices_.swap(devices);
      const bool found = device() != nullptr;
      if (!found && devices_.size() == 1 && selected_device_.empty()) selected_device_ = devices_[0].id;
      ESP_LOGI(TAG, "DLNA discovery #%u, %u renderers", static_cast<unsigned>(id),
               static_cast<unsigned>(devices_.size()));
      const auto next = layout::after_discovery(waiting_ && page_ == Page::OPTIONS, devices_.size(),
                                                found);
      waiting_ = false;
      if (next == layout::Discovery::EMPTY) note_ = tr(ok ? "no_devices" : "error");
      else if (next == layout::Discovery::SELECT || (next == layout::Discovery::PLAY && !device())) {
        open_picker(Picker::DEVICE);
      } else if (next == layout::Discovery::PLAY) play();
      else if (picker_ == Picker::DEVICE) offset_ = 0;
      render();
      return;
    }
    if (id != request_) return;
    const Request kind = pending_;
    cancel();
    ESP_LOGI(TAG, "Filmix reply #%u ok=%d", static_cast<unsigned>(id), ok);
    if (!ok) {
      note_ = tr(kind == Request::PLAY || kind == Request::TRANSPORT ? "play_failed" : "error");
    } else if (kind == Request::SEARCH) {
      results_.clear();
      for (int i = 0; i < 6; ++i) {
        const auto suffix = std::to_string(i);
        Result entry{result["title" + suffix] | "", result["url" + suffix] | ""};
        if (!entry.title.empty() && !entry.url.empty()) results_.push_back(entry);
      }
      page_ = Page::RESULTS;
      note_ = tr(results_.empty() ? "no_results" : "choose_result");
    } else if (kind == Request::MOVIE || kind == Request::SERIES) {
      if (kind == Request::MOVIE) parse_movie(result);
      else parse_series(result);
      if (translations_.empty() && kind == Request::MOVIE && selected_content_type_ == ContentType::UNKNOWN)
        fetch_options(true);
      else if (translations_.empty()) note_ = tr(kind == Request::SERIES ? "series_not_ready" : "unavailable");
      else note_ = tr("choose_option");
    } else if (kind == Request::PLAY || kind == Request::TRANSPORT) {
      if (result["ok"].is<bool>() && !result["ok"].as<bool>()) note_ = tr("play_failed");
      else if (kind == Request::PLAY) {
        page_ = Page::PLAYBACK;
        paused_ = false;
        note_ = tr("play_ok");
        const int actual_quality = result["quality"] | 0;
        if (actual_quality > 0) active_quality_ = actual_quality;
        active_voice_ = result["translation"] | active_voice_;
      } else if (transport_ == "stop") {
        to_search(false);
        note_ = tr("stopped");
      } else {
        paused_ = transport_ == "pause";
        note_ = tr(paused_ ? "paused" : "resumed");
      }
    }
    render();
  }

 private:
  enum class Page { SEARCH, RESULTS, OPTIONS, PLAYBACK };
  enum class Picker { NONE, VOICE, SEASON, EPISODE, QUALITY, DEVICE };
  enum class Request { NONE, SEARCH, MOVIE, SERIES, PLAY, TRANSPORT };
  enum class Action { KEY, DELETE_KEY, SPACE, LANG, SEARCH, CLEAR, RESULT, PICKER, SELECT,
                      PREV, NEXT, REFRESH, PLAY, TOGGLE, STOP, NEW_SEARCH, BACK, RETRY };
  struct Hit { Rect rect; Action action; size_t value; };

  enum class ContentType : uint8_t { UNKNOWN, MOVIE, SERIES };

  static ContentType content_type_from_url(const std::string &url) {
    if (url.find("/film/") != std::string::npos || url.find("/mult/") != std::string::npos)
      return ContentType::MOVIE;
    if (url.find("/seria/") != std::string::npos || url.find("/multser/") != std::string::npos)
      return ContentType::SERIES;
    return ContentType::UNKNOWN;
  }

  struct Result {
    std::string title;
    std::string url;
  };
  struct Device {
    std::string id;
    std::string name;
  };
  struct Episode {
    int number = 0;
    std::vector<int> qualities;
  };
  struct Season {
    int number = 0;
    std::vector<Episode> episodes;
  };
  struct Translation {
    std::string name;
    std::vector<int> qualities;
    std::vector<Season> seasons;
  };

  void parse_movie(JsonObjectConst result) {
    selected_title_ = result["title"] | selected_title_;
    series_mode_ = false;
    translations_.clear();
    for (JsonObjectConst item : result["options"].as<JsonArrayConst>()) {
      Translation translation;
      translation.name = item["translation"] | "";
      for (JsonVariantConst quality : item["qualities"].as<JsonArrayConst>()) {
        const int value = quality | 0;
        if (value > 0) translation.qualities.push_back(value);
      }
      if (!translation.name.empty() && !translation.qualities.empty()) translations_.push_back(translation);
    }
    translation_index_ = season_index_ = episode_index_ = quality_index_ = 0;
  }

  void parse_series(JsonObjectConst result) {
    selected_title_ = result["title"] | selected_title_;
    series_mode_ = true;
    translations_.clear();
    for (JsonObjectConst item : result["options"].as<JsonArrayConst>()) {
      Translation translation;
      translation.name = item["translation"] | "";
      for (JsonObjectConst season_item : item["seasons"].as<JsonArrayConst>()) {
        Season season;
        season.number = season_item["season"] | 0;
        for (JsonObjectConst episode_item : season_item["episodes"].as<JsonArrayConst>()) {
          Episode episode;
          episode.number = episode_item["episode"] | 0;
          for (JsonVariantConst quality : episode_item["qualities"].as<JsonArrayConst>()) {
            const int value = quality | 0;
            if (value > 0) episode.qualities.push_back(value);
          }
          if (episode.number > 0 && !episode.qualities.empty()) season.episodes.push_back(episode);
        }
        if (season.number > 0 && !season.episodes.empty()) translation.seasons.push_back(season);
      }
      if (!translation.name.empty() && !translation.seasons.empty()) translations_.push_back(translation);
    }
    translation_index_ = season_index_ = episode_index_ = quality_index_ = 0;
  }

  const std::vector<Season> *selected_seasons() const {
    if (translation_index_ >= translations_.size()) return nullptr;
    return &translations_[translation_index_].seasons;
  }

  const std::vector<Episode> *selected_episodes() const {
    const auto *seasons = selected_seasons();
    if (!seasons || season_index_ >= seasons->size()) return nullptr;
    return &(*seasons)[season_index_].episodes;
  }

  const Season *selected_season() const {
    const auto *seasons = selected_seasons();
    if (!seasons || season_index_ >= seasons->size()) return nullptr;
    return &(*seasons)[season_index_];
  }

  const Episode *selected_episode() const {
    const auto *episodes = selected_episodes();
    if (!episodes || episode_index_ >= episodes->size()) return nullptr;
    return &(*episodes)[episode_index_];
  }

  const std::vector<int> *selected_qualities() const {
    if (series_mode_) {
      const auto *episode = selected_episode();
      return episode ? &episode->qualities : nullptr;
    }
    if (translation_index_ >= translations_.size()) return nullptr;
    return &translations_[translation_index_].qualities;
  }

  const char *tr(const char *key) const { return plugin_->text(key); }

  const Device *device() const {
    for (const auto &d : devices_) if (d.id == selected_device_) return &d;
    return nullptr;
  }

  void cancel() {
    pending_ = Request::NONE;
    request_ = 0;
    waiting_ = false;
  }

  void to_search(bool clear) {
    cancel();
    page_ = Page::SEARCH;
    picker_ = Picker::NONE;
    note_ = tr("keyboard_hint");
    if (clear) {
      query_.clear();
      results_.clear();
    }
  }

  uint32_t submit(JsonDocument &request, const char *command) {
    request["ask"] = "call_service:filmix_dlna.command";
    request["data"]["command"] = command;
    const auto id = tessera::send(plugin_, request.as<JsonObjectConst>());
    ESP_LOGI(TAG, "Filmix %s #%u", command, static_cast<unsigned>(id));
    return id;
  }

  void track(Request kind, uint32_t id, const char *status) {
    request_ = id;
    pending_ = id ? kind : Request::NONE;
    request_started_ = millis();
    note_ = tr(id ? status : "send_failed");
  }

  void discover() {
    if (discovery_) return;
    JsonDocument request;
    discovery_ = submit(request, "devices");
    discovery_started_ = millis();
    if (!discovery_) {
      waiting_ = false;
      note_ = tr("send_failed");
    }
  }

  void search() {
    query_ = layout::trimmed(query_);
    if (layout::characters(query_) < 2) {
      note_ = tr("empty_query");
      return;
    }
    JsonDocument request;
    request["ask"] = "call_service:filmix_dlna.search";
    request["data"]["query"] = query_;
    track(Request::SEARCH, tessera::send(plugin_, request.as<JsonObjectConst>()), "searching");
  }

  void fetch_options(bool series) {
    series_mode_ = series;
    JsonDocument request;
    request["data"]["url"] = selected_url_;
    track(series ? Request::SERIES : Request::MOVIE, submit(request, series ? "series" : "movie"), "loading");
  }

  void play() {
    const auto *qualities = selected_qualities();
    if (!qualities || quality_index_ >= qualities->size() || translation_index_ >= translations_.size()) {
      note_ = tr("unavailable");
      return;
    }
    if (devices_.empty()) {
      waiting_ = true;
      note_ = tr("discovering");
      discover();
      return;
    }
    if (!device()) { open_picker(Picker::DEVICE); return; }
    active_device_ = device()->id;
    active_name_ = device()->name;
    active_voice_ = translations_[translation_index_].name;
    active_quality_ = (*qualities)[quality_index_];
    // The full media URL stays in Home Assistant. The panel sends the page and selection only.
    JsonDocument request;
    request["data"]["url"] = selected_url_;
    request["data"]["quality"] = active_quality_;
    request["data"]["translation"] = active_voice_;
    request["data"]["renderer_id"] = active_device_;
    if (series_mode_) {
      const auto *season = selected_season();
      const auto *episode = selected_episode();
      if (!season || !episode) { note_ = tr("series_not_ready"); return; }
      request["data"]["season"] = season->number;
      request["data"]["episode"] = episode->number;
    }
    track(Request::PLAY, submit(request, series_mode_ ? "play_episode" : "play_movie"), "playing");
  }

  void transport(const char *command) {
    JsonDocument request;
    request["data"]["renderer_id"] = active_device_;
    transport_ = command;
    track(Request::TRANSPORT, submit(request, command), "sending");
  }

  size_t option_count() const {
    switch (picker_) {
      case Picker::VOICE: return translations_.size();
      case Picker::SEASON: return selected_seasons() ? selected_seasons()->size() : 0;
      case Picker::EPISODE: return selected_episodes() ? selected_episodes()->size() : 0;
      case Picker::QUALITY: return selected_qualities() ? selected_qualities()->size() : 0;
      case Picker::DEVICE: return devices_.size();
      default: return 0;
    }
  }

  size_t current(Picker kind) const {
    switch (kind) {
      case Picker::VOICE: return translation_index_;
      case Picker::SEASON: return season_index_;
      case Picker::EPISODE: return episode_index_;
      case Picker::QUALITY: return quality_index_;
      case Picker::DEVICE:
        for (size_t i = 0; i < devices_.size(); ++i) if (devices_[i].id == selected_device_) return i;
        return devices_.size();
      default: return 0;
    }
  }

  const char *caption(Picker kind) const {
    switch (kind) {
      case Picker::VOICE: return tr("choose_translation");
      case Picker::SEASON: return tr("choose_season");
      case Picker::EPISODE: return tr("choose_episode");
      case Picker::QUALITY: return tr("choose_quality");
      default: return tr("choose_device");
    }
  }

  std::string option(Picker kind, size_t i) const {
    switch (kind) {
      case Picker::VOICE: return translations_[i].name;
      case Picker::SEASON: return std::to_string((*selected_seasons())[i].number);
      case Picker::EPISODE: return std::to_string((*selected_episodes())[i].number);
      case Picker::QUALITY: {
        const auto q = (*selected_qualities())[i];
        return std::to_string(q) + "p" + (q == 1080 ? "  Full HD" : q == 720 ? "  HD" : q == 2160 ? "  4K" : "");
      }
      case Picker::DEVICE:
        if (discovery_) return tr("discovering");
        if (i < devices_.size()) return devices_[i].name;
        return tr(devices_.empty() ? "no_devices" : "select_tv");
      default: return "";
    }
  }

  void open_picker(Picker kind) {
    picker_ = kind;
    const auto index = current(kind);
    offset_ = layout::first_page(index < option_count() ? index : 0, PER_PAGE);
    note_ = tr("choose_option");
    if (kind == Picker::DEVICE && devices_.empty()) discover();
  }

  void select(size_t i) {
    if (i >= option_count()) return;
    switch (picker_) {
      case Picker::VOICE: translation_index_ = i; season_index_ = episode_index_ = quality_index_ = 0; break;
      case Picker::SEASON: season_index_ = i; episode_index_ = quality_index_ = 0; break;
      case Picker::EPISODE: episode_index_ = i; quality_index_ = 0; break;
      case Picker::QUALITY: quality_index_ = i; break;
      case Picker::DEVICE: selected_device_ = devices_[i].id; break;
      default: break;
    }
    picker_ = Picker::NONE;
  }

  void dispatch(Action action, size_t i) {
    switch (action) {
      case Action::CLEAR: query_.clear(); note_ = tr("keyboard_hint"); break;
      case Action::LANG: russian_ = !russian_; break;
      case Action::DELETE_KEY: layout::erase_last(query_); note_ = tr("keyboard_hint"); break;
      case Action::KEY:
      case Action::SPACE:
        if (layout::characters(query_) >= 120) { note_ = tr("limit"); break; }
        query_ += action == Action::SPACE ? " " : keys_[i];
        note_ = tr("keyboard_hint");
        break;
      case Action::SEARCH: search(); break;
      case Action::RESULT:
        selected_title_ = results_[i].title;
        selected_url_ = results_[i].url;
        selected_content_type_ = content_type_from_url(selected_url_);
        translations_.clear();
        page_ = Page::OPTIONS;
        fetch_options(selected_content_type_ == ContentType::SERIES);
        break;
      case Action::RETRY: fetch_options(selected_content_type_ == ContentType::SERIES); break;
      case Action::PICKER: open_picker(static_cast<Picker>(i)); break;
      case Action::SELECT: select(i); break;
      case Action::NEXT: offset_ += PER_PAGE; break;
      case Action::PREV: if (offset_ >= PER_PAGE) offset_ -= PER_PAGE; break;
      case Action::REFRESH: discover(); break;
      case Action::PLAY: play(); break;
      case Action::TOGGLE: transport(paused_ ? "resume" : "pause"); break;
      case Action::STOP: transport("stop"); break;
      case Action::NEW_SEARCH: to_search(true); break;
      default: break;
    }
  }

  // Keep the LVGL objects for the lifetime of the card. Only visible rectangles accept taps.
  void target(Rect r, Action a, size_t value = 0) {
    if (hit_count_ < MAX_ITEMS) hits_[hit_count_++] = {r, a, value};
  }

  static void place(lv_obj_t *obj, Rect r) {
    lv_obj_set_pos(obj, r.x, r.y);
    lv_obj_set_size(obj, std::max(1, r.w), std::max(1, r.h));
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
  }

  void box(Rect r, theme::Role role, int radius = 12) {
    if (box_count_ >= MAX_ITEMS) return;
    auto &b = boxes_[box_count_++];
    if (!b) b = ui::block(ground_, role);
    place(b, r);
    lv_obj_set_style_bg_color(b, ui::color(role), LV_PART_MAIN);
    lv_obj_set_style_radius(b, std::min(r.h / 2, ui::px(radius)), LV_PART_MAIN);
  }

  void words(Rect r, const std::string &text, Font font = Font::BODY_LARGE,
             theme::Role role = theme::INK, bool center = false) {
    if (label_count_ >= MAX_ITEMS || r.h <= 0 || r.w <= 0) return;
    auto &label = labels_[label_count_++];
    if (!label) label = ui::label(parent_, font, role);
    ui::set_font(label, font);
    ui::set_color(label, role);
    const int h = std::min(r.h, ui::line_height(font));
    place(label, {r.x, r.y + (r.h - h) / 2, r.w, h});
    lv_obj_set_style_text_align(label, center ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    ui::set_text(label, text);
  }

  void glyph(Rect r, uint32_t code, theme::Role color = theme::INK) {
    words(r, ui::icon(code), Font::ICON_SMALL, color, true);
  }

  void button(Rect r, const std::string &name, Action action, bool primary = false, uint32_t symbol = 0) {
    const auto ink = primary ? theme::ON_ACCENT : theme::INK;
    box(r, primary ? theme::BAUHAUS_RED : theme::BUTTON);
    if (symbol && name.empty()) glyph(r, symbol, ink);
    else if (symbol && r.w > ui::px(135)) {
      const int icon = ui::line_height(Font::ICON_SMALL);
      const int title = std::min(r.w - icon - gap_, ui::text_width(name, Font::BODY_LARGE));
      const int start = r.x + (r.w - icon - gap_ - title) / 2;
      glyph({start, r.y, icon, r.h}, symbol, ink);
      words({start + icon + gap_, r.y, title + 1, r.h}, name, Font::BODY_LARGE, ink, true);
    } else words(r, name, Font::BODY_LARGE, ink, true);
    target(r, action);
  }

  // A local, theme-based cinema illustration. No network images or sample metadata in firmware.
  void banner(int h, const std::string &title, const std::string &line) {
    if (!sky_) {
      sky_ = ui::block(ground_, theme::INSTRUMENT);
      lv_obj_set_style_clip_corner(sky_, true, LV_PART_MAIN);
      lv_obj_set_style_bg_grad_dir(sky_, LV_GRAD_DIR_VER, LV_PART_MAIN);
      for (auto &layer : layers_) layer = ui::block(sky_, theme::INSTRUMENT);
    }
    place(sky_, {0, 0, width_, h});
    const auto base = ui::color(theme::INSTRUMENT);
    const auto warm = ui::color(series_mode_ ? theme::MARK_PURPLE : theme::BAUHAUS_RED);
    const auto light = ui::color(series_mode_ ? theme::ACCENT : theme::MARK_AMBER);
    lv_obj_set_style_bg_color(sky_, lv_color_mix(warm, base, 195), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(sky_, light, LV_PART_MAIN);
    lv_obj_set_style_radius(sky_, ui::px(15), LV_PART_MAIN);
    const int diameter = std::min(width_ / 3, h * 2 / 3);
    const int start = h - ui::line_height(Font::HEADLINE) - ui::line_height(Font::BODY) - 2 * gap_;
    auto layer = [&](int i, Rect r, lv_color_t color) {
      place(layers_[i], r);
      lv_obj_set_style_bg_color(layers_[i], color, LV_PART_MAIN);
      lv_obj_set_style_radius(layers_[i], r.h / 2, LV_PART_MAIN);
    };
    layer(0, {width_ * 7 / 10 - diameter / 2, h / 12, diameter, diameter},
          lv_color_mix(ui::color(theme::ON_ACCENT), light, 155));
    layer(1, {-width_ / 2, h * 3 / 10, width_ * 6 / 5, h * 2}, lv_color_mix(warm, base, 175));
    layer(2, {width_ / 4, h * 4 / 10, width_ * 3 / 2, h * 2}, lv_color_mix(warm, base, 90));
    layer(3, {-width_ / 2, std::max(0, start - gap_), width_ * 2, h * 2}, base);
    const int inset = 2 * gap_;
    const int top = std::max(0, start);
    const int bottom = std::max(0, h - gap_ - ui::line_height(Font::BODY));
    const auto size = ui::text_width(title, Font::HEADLINE) <= width_ - 2 * inset ? Font::HEADLINE : Font::TITLE;
    words({inset, top, width_ - 2 * inset, bottom - top}, title, size, theme::INSTRUMENT_INK);
    words({inset, bottom, width_ - 2 * inset, h - bottom}, line, Font::BODY, theme::INSTRUMENT_INK);
  }

  void option_row(Rect r, Picker kind, uint32_t symbol) {
    box(r, theme::BUTTON);
    const int side = std::min(r.w / 5, ui::px(42));
    if (symbol) glyph({r.x + gap_, r.y, side, r.h}, symbol, theme::INK_SOFT);
    const int x = r.x + (symbol ? side + 2 * gap_ : gap_ * 2);
    const int w = r.x + r.w - x - side;
    const auto value = option(kind, current(kind));
    const int body = ui::line_height(Font::BODY);
    const int title = ui::line_height(Font::TITLE);
    if (r.h >= body + title) {
      const int y = r.y + (r.h - body - title) / 2;
      words({x, y, w, body}, caption(kind), Font::BODY, theme::MUTED);
      words({x, y + body, w, title}, value, Font::TITLE);
    } else {
      words({x, r.y, w, r.h}, std::string(caption(kind)) + " " + value, Font::BODY);
    }
    glyph({r.x + r.w - side, r.y, side, r.h}, 0xF0140, theme::MUTED);
    target(r, Action::PICKER, static_cast<size_t>(kind));
  }

  void draw_search() {
    const int line = ui::line_height(Font::BODY);
    const int top = std::min(height_ / 7, ui::px(68));
    const int field = std::min(height_ / 7, ui::px(60));
    const int bottom = std::min(height_ / 6, ui::px(60));
    words({0, 0, width_, top}, tr("search_prompt"), Font::HEADLINE);
    const Rect input{0, top, width_, field};
    box(input, theme::BUTTON);
    const int room = width_ - field - 2 * gap_;
    std::string tail = query_;
    while (!tail.empty() && ui::text_width(tail, Font::BODY_LARGE) > room) {
      size_t skip = 1;
      while (skip < tail.size() && (static_cast<unsigned char>(tail[skip]) & 0xC0) == 0x80) ++skip;
      tail.erase(0, skip);
    }
    words({gap_, top, room, field}, tail.empty() ? tr("type_title") : tail, Font::BODY_LARGE,
          tail.empty() ? theme::MUTED : theme::INK);
    if (!query_.empty()) {
      const Rect clear{width_ - field, top, field, field};
      glyph(clear, 0xF0156, theme::MUTED);
      target(clear, Action::CLEAR);
    }
    const int hint = std::min(height_ / 9, line + 3 * gap_);
    words({0, top + field, width_, hint}, note_, Font::BODY, theme::MUTED, true);
    const int y = top + field + hint;
    const int key_gap = std::max(2, std::min(gap_ / 2, width_ / 95));
    const Rect keyboard{0, y, width_, height_ - y - bottom - gap_};
    static const char *const ru[] = {"йцукенгшщзхъ", "фывапролджэ", "ячсмитьбюё"};
    static const char *const en[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
    size_t index = 0;
    for (int j = 0; j < 3; ++j) {
      const std::string letters = russian_ ? ru[j] : en[j];
      const int count = static_cast<int>(layout::characters(letters));
      auto row = keyboard.row(j, 4, gap_);
      const int inset = j * width_ / 34;
      row.x += inset;
      row.w -= 2 * inset;
      const int bytes = russian_ ? 2 : 1;
      for (int i = 0; i < count; ++i) {
        const auto key = row.column(i, count, key_gap);
        keys_[index] = letters.substr(i * bytes, bytes);
        box(key, theme::BUTTON, 7);
        words(key, keys_[index], Font::TITLE, theme::INK, true);
        target(key, Action::KEY, index++);
      }
    }
    const Rect tools = keyboard.row(3, 4, gap_);
    const auto lang = tools.column(0, 4, key_gap);
    const auto del = tools.column(3, 4, key_gap);
    button(lang, russian_ ? "EN" : "RU", Action::LANG);
    button({lang.w + key_gap, tools.y, del.x - lang.w - 2 * key_gap, tools.h}, tr("space"), Action::SPACE);
    button(del, "DEL", Action::DELETE_KEY);
    button({0, height_ - bottom, width_, bottom}, tr("find"), Action::SEARCH, true);
  }

  void draw_results() {
    const int title = std::min(height_ / 9, ui::px(54));
    const int hint = std::min(height_ / 10, ui::px(35));
    const int bottom = std::min(height_ / 7, ui::px(50));
    words({0, 0, width_, title}, query_, Font::HEADLINE);
    words({0, title, width_, hint}, note_, Font::BODY, theme::MUTED);
    Rect area{0, title + hint + gap_, width_, height_ - title - hint - 3 * gap_ - bottom};
    const int side = std::min(ui::px(38), width_ / 7);
    for (size_t i = 0; i < results_.size(); ++i) {
      const auto r = area.row(static_cast<int>(i), 6, gap_);
      box(r, theme::BUTTON);
      glyph({gap_, r.y, side, r.h}, content_type_from_url(results_[i].url) == ContentType::SERIES ?
            0xF0502 : 0xF0FCE, theme::BAUHAUS_RED);
      words({side + gap_ * 2, r.y, width_ - 2 * side - gap_ * 2, r.h}, results_[i].title, Font::TITLE);
      glyph({width_ - side, r.y, side, r.h}, 0xF0142, theme::MUTED);
      target(r, Action::RESULT, i);
    }
    button({0, height_ - bottom, width_, bottom}, tr("back"), Action::BACK, false, 0xF0141);
  }

  void draw_picker() {
    const bool devices = picker_ == Picker::DEVICE;
    const int top = std::min(height_ / 8, ui::px(55));
    const int bottom = std::min(height_ / 7, ui::px(54));
    const int count = static_cast<int>(option_count());
    const int number = count ? 1 + (count - 1) / PER_PAGE : 1;
    const bool pages = number > 1;
    words({0, 0, width_, top}, caption(picker_), Font::HEADLINE);
    const Rect list{0, top + gap_, width_, height_ - top - bottom - 3 * gap_ - (pages ? bottom + gap_ : 0)};
    const bool scanning = devices && discovery_;
    if (!count || scanning) {
      words(list, tr(scanning ? "discovering" : devices ? "no_devices" : "unavailable"),
            Font::TITLE, theme::MUTED, true);
    } else {
      const int check = std::min(width_ / 6, ui::px(46));
      for (size_t i = offset_; i < option_count() && i < offset_ + PER_PAGE; ++i) {
        const auto r = list.row(static_cast<int>(i - offset_), PER_PAGE, gap_);
        const bool selected = i == current(picker_);
        box(r, selected ? theme::ACCENT_TINT : theme::BUTTON);
        words({gap_ * 2, r.y, width_ - check - gap_ * 2, r.h}, option(picker_, i), Font::TITLE);
        if (selected) glyph({width_ - check, r.y, check, r.h}, 0xF012C, theme::ACCENT_ICON);
        target(r, Action::SELECT, i);
      }
    }
    const Rect foot{0, height_ - bottom, width_, bottom};
    if (pages && !scanning) {
      const Rect paging{0, foot.y - bottom - gap_, width_, bottom};
      if (offset_) button(paging.column(0, 3, gap_), "", Action::PREV, false, 0xF0141);
      const auto position = std::to_string(offset_ / PER_PAGE + 1) + " / " + std::to_string(number);
      words(paging.column(1, 3, gap_), position, Font::BODY, theme::MUTED, true);
      if (offset_ + PER_PAGE < option_count()) button(paging.column(2, 3, gap_), "", Action::NEXT, false, 0xF0142);
    }
    if (devices && !scanning) {
      button(foot.column(0, 2, gap_), tr("back"), Action::BACK);
      button(foot.column(1, 2, gap_), tr("refresh"), Action::REFRESH, true);
    } else button(foot, tr("back"), Action::BACK, false, 0xF0141);
  }

  std::string kind_line() const {
    if (!series_mode_) return tr("movie");
    const auto *s = selected_season();
    const auto *e = selected_episode();
    if (!s || !e) return tr("serial");
    return std::string(tr("choose_season")) + " " + std::to_string(s->number) + "   " +
           tr("choose_episode") + " " + std::to_string(e->number);
  }

  void draw_options() {
    const int cta = std::min(height_ / 7, ui::px(62));
    const int hint = std::min(height_ / 10, ui::line_height(Font::BODY) + 2 * gap_);
    const int rows = series_mode_ ? 4 : 3;
    const int content = height_ - hint - cta - gap_;
    const int top = std::max(height_ / 4, content - rows * (ui::px(73) + gap_));
    banner(top, selected_title_, kind_line());
    words({0, top, width_, hint}, note_, Font::BODY, theme::MUTED, true);
    const Rect list{0, top + hint, width_, height_ - cta - gap_ - top - hint};
    const Rect footer{0, height_ - cta, width_, cta};
    if (translations_.empty()) {
      if (!request_) button(footer, tr("retry"), Action::RETRY, true);
      return;
    }
    option_row(list.row(0, rows, gap_), Picker::VOICE, 0xF02CB);
    if (series_mode_) {
      const auto pair = list.row(1, rows, gap_);
      option_row(pair.column(0, 2, gap_), Picker::SEASON, 0);
      option_row(pair.column(1, 2, gap_), Picker::EPISODE, 0);
    }
    option_row(list.row(rows - 2, rows, gap_), Picker::QUALITY, 0xF0379);
    option_row(list.row(rows - 1, rows, gap_), Picker::DEVICE, 0xF0118);
    if (request_ || waiting_) {
      box(footer, theme::TRACK);
      words(footer, tr(waiting_ ? "discovering" : "sending"), Font::TITLE, theme::INK_SOFT, true);
    } else button(footer, tr("play"), Action::PLAY, true, 0xF040A);
  }

  void draw_playback() {
    const int bar = std::min(height_ / 6, ui::px(62));
    const int top = height_ - bar * 4 - 4 * gap_;
    banner(top, selected_title_, kind_line() + "   " + std::to_string(active_quality_) + "p");
    const Rect device_row{0, top + gap_, width_, bar};
    box(device_row, theme::BUTTON);
    const int side = std::min(width_ / 5, ui::px(48));
    glyph({0, device_row.y, side, bar}, 0xF0118, theme::MARK_GREEN);
    words({side, device_row.y, width_ - side - gap_, bar}, active_name_, Font::TITLE);
    const int y = device_row.y + bar + gap_;
    words({0, y, width_, bar / 2}, active_voice_, Font::TITLE, theme::INK, true);
    words({0, y + bar / 2, width_, bar / 2}, note_, Font::BODY, theme::MUTED, true);
    const Rect keys{0, y + bar + gap_, width_, bar};
    const int split = width_ * 2 / 3;
    button({0, keys.y, split - gap_, bar}, tr(paused_ ? "resume" : "pause"), Action::TOGGLE, true,
           paused_ ? 0xF040A : 0xF03E4);
    button({split, keys.y, width_ - split, bar}, tr("stop"), Action::STOP);
    button({0, height_ - bar, width_, bar}, tr("search_again"), Action::NEW_SEARCH);
  }

  void render() {
    const size_t old_boxes = box_count_, old_labels = label_count_;
    hit_count_ = box_count_ = label_count_ = 0;
    gap_ = std::max(2, std::min({ui::px(8), height_ / 48, width_ / 36}));
    if (sky_) lv_obj_add_flag(sky_, LV_OBJ_FLAG_HIDDEN);
    if (picker_ != Picker::NONE) draw_picker();
    else if (page_ == Page::SEARCH) draw_search();
    else if (page_ == Page::RESULTS) draw_results();
    else if (page_ == Page::OPTIONS) draw_options();
    else draw_playback();
    for (size_t i = box_count_; i < old_boxes; ++i) lv_obj_add_flag(boxes_[i], LV_OBJ_FLAG_HIDDEN);
    for (size_t i = label_count_; i < old_labels; ++i) lv_obj_add_flag(labels_[i], LV_OBJ_FLAG_HIDDEN);
  }

  static constexpr size_t MAX_ITEMS = 44;
  static constexpr int PER_PAGE = 6;
  Filmix *plugin_;
  lv_obj_t *parent_{}, *ground_{}, *sky_{}, *layers_[4]{};
  lv_obj_t *boxes_[MAX_ITEMS]{}, *labels_[MAX_ITEMS]{};
  Hit hits_[MAX_ITEMS]{};
  size_t box_count_ = 0, label_count_ = 0, hit_count_ = 0;
  int width_ = 0, height_ = 0, gap_ = 0;
  Page page_ = Page::SEARCH;
  Picker picker_ = Picker::NONE;
  Request pending_ = Request::NONE;
  uint32_t request_ = 0, discovery_ = 0, request_started_ = 0, discovery_started_ = 0;
  std::string query_, selected_url_, selected_title_, selected_device_, note_;
  std::string active_device_, active_name_, active_voice_, transport_;
  std::string keys_[33];
  ContentType selected_content_type_ = ContentType::UNKNOWN;
  std::vector<Result> results_;
  std::vector<Device> devices_;
  std::vector<Translation> translations_;
  size_t translation_index_ = 0, season_index_ = 0, episode_index_ = 0, quality_index_ = 0, offset_ = 0;
  int active_quality_ = 0;
  bool series_mode_ = false, russian_ = true, waiting_ = false, paused_ = false;
};

void Filmix::setup() {
  ESP_LOGI(TAG, "Filmix plugin setup: plugin_id=%s", plugin_id());
  add_tile("browse", [this]() { return new FilmixTile(this); });
  add_card("browse", [this]() { return new FilmixCard(this); }, true);
}

void Filmix::on_message(JsonObjectConst message) {
  if (open_card_) open_card_->answer(message);
}

}  // namespace esphome::filmix
