/* Explicit instantiations for test_mros2_shutdown, as
 * mros2_header_generator/templates_generator.py writes them for an app. */
#include "std_msgs/msg/int32.hpp"

template mros2::Publisher mros2::Node::create_publisher<std_msgs::msg::Int32>(const std::string& topic_name, const mros2::QoSProfile& qos);
template bool mros2::Publisher::publish(std_msgs::msg::Int32 &msg);

template mros2::Subscriber mros2::Node::create_subscription(const std::string& topic_name, const mros2::QoSProfile& qos, void (*fp)(std_msgs::msg::Int32*));
template bool mros2::Subscriber::payload_validator<std_msgs::msg::Int32>(void *callee, const rtps::ReaderCacheChange &cacheChange);
template void mros2::Subscriber::callback_handler<std_msgs::msg::Int32>(void *callee, const rtps::ReaderCacheChange &cacheChange);

#include "legacy_message.hpp"

template mros2::Publisher mros2::Node::create_publisher<test_msgs::msg::LegacyMessage>(const std::string& topic_name, const mros2::QoSProfile& qos);
template bool mros2::Publisher::publish(test_msgs::msg::LegacyMessage &msg);

#include "unbounded_message.hpp"

template mros2::Publisher mros2::Node::create_publisher<test_msgs::msg::Unbounded>(const std::string& topic_name, const mros2::QoSProfile& qos);
template bool mros2::Publisher::publish(test_msgs::msg::Unbounded &msg);

#include "underreport_message.hpp"

template mros2::Publisher mros2::Node::create_publisher<test_msgs::msg::Underreport>(const std::string& topic_name, const mros2::QoSProfile& qos);
template bool mros2::Publisher::publish(test_msgs::msg::Underreport &msg);
